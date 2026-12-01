#!/usr/bin/env python3
"""Regression gate for nanohardcore: builds the measurement programs, runs them and
fails (exit 1) when a measured property leaves its tolerance. Every limit below is
a claim made in README.md / docs/ - change the code, not the limit, unless the claim
itself is deliberately revised (and then update the docs in the same PR).

Run: python3 test/check.py   (needs gcc, numpy, scipy)"""
import math, os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
B = os.path.join(ROOT, "build")
os.makedirs(B, exist_ok=True)
CC = os.environ.get("CC", "gcc")
FLAGS = ["-O2", "-std=gnu99"]
DSP = ["dsp/bd909.c", "dsp/sd909.c", "dsp/metal909.c", "dsp/hh909.c", "dsp/cym909.c", "dsp/cb909.c", "dsp/tom909.c", "dsp/clap909.c", "dsp/rs909.c", "dsp/sherman.c", "dsp/mackie.c", "dsp/mkcirc.c", "dsp/seq.c", "dsp/chain.c"]
fails = []


def build(name, srcs):
    out = os.path.join(B, name)
    subprocess.run([CC, *FLAGS, "-o", out, *srcs, "-lm"], cwd=ROOT, check=True)
    return out


def run(cmd):
    return subprocess.run(cmd, cwd=ROOT, check=True, capture_output=True, text=True).stdout


def check(name, ok, detail):
    print(f"[{'ok ' if ok else 'FAIL'}] {name}: {detail}")
    if not ok:
        fails.append(name)


def st(a, b):
    return 12 * math.log2(max(a, 1e-9) / b)


# 909 pitch track against measured units (TUNE mid / max), body hold
fit = build("fit909", ["test/fit909.c", "dsp/bd909.c"])
p = lambda o: {int(a): float(b) for a, b in re.findall(r"(\d+)ms:(\d+)Hz", o)}
mid = run([fit, "0.5", "0.5"])
hi = run([fit, "1.0", "0.5"])
m, h = p(mid), p(hi)
check("909 230 Hz @5 ms", abs(st(m[5], 230)) < 1.0, f"{m[5]:.0f} Hz")
check("909 160 Hz @10 ms", abs(st(m[10], 160)) < 1.0, f"{m[10]:.0f} Hz")
check("909 rest ~47 Hz @80 ms", abs(st(m[80], 47)) < 0.7, f"{m[80]:.0f} Hz")
check("909 TUNE max 111 Hz @40 ms", abs(st(h[40], 111)) < 1.5, f"{h[40]:.0f} Hz")
hold = float(re.search(r"hold\(-1dB\) (\d+)ms", mid).group(1))
check("909 body hold (decay .5)", 30 <= hold <= 80, f"{hold:.0f} ms")

# Sherman ADSR > F: depth relative to the FREQ setting (owner's wish, 2026-11-29)
v = dict(re.findall(r"(\w+) ([-\d.]+)", run([build("envdepth", ["test/envdepth.c", "dsp/sherman.c"])])))
v = {k: float(x) for k, x in v.items()}
check("Sherman ADSR>F +1 sweeps from FREQ to the top, wherever FREQ is", abs(v["up_full_lo"] - 8000) < 10 and abs(v["up_full_hi"] - 8000) < 10, f"{v['up_full_lo']:.0f} / {v['up_full_hi']:.0f} Hz (fmax 8000)")
check("Sherman ADSR>F +0.5 = halfway in octaves", abs(v["half_lo"] - (200 * 8000) ** 0.5) < 15, f"{v['half_lo']:.0f} Hz (verwacht {(200 * 8000) ** 0.5:.0f})")
check("Sherman ADSR>F 0 and envelope 0 leave FREQ alone", abs(v["zero"] - 200) < 1 and abs(v["env0"] - 200) < 1, f"{v['zero']:.0f} / {v['env0']:.0f} Hz")
check("Sherman ADSR>F -1 sweeps down to the bottom (2 Hz)", abs(v["down_full_lo"] - 2) < 0.05, f"{v['down_full_lo']:.2f} Hz")

# Mackie EQ: circuit simulation vs published ranges
eq = build("eqresp", ["test/eqresp.c", "dsp/mackie.c", "dsp/mkcirc.c"])
r = lambda o: {int(a): float(b) for a, b in re.findall(r"(\d+):([+-]\d+\.\d)", o)}
lo, mi, hs = (r(run([eq, *a])) for a in (["0", "0", "1", "0"], ["0", "1", "0", "0"], ["1", "0", "0", "0"]))
check("Mackie LOW +14 dB @80 Hz", abs(lo[80] - 14.2) < 1.0, f"{lo[80]:+.1f} dB")
check("Mackie MID +13 dB @2.5 kHz", abs(mi[2500] - 13.2) < 1.0, f"{mi[2500]:+.1f} dB")
sw_lo, sw_hi = (r(run([eq, "0", "1", "0", "0", x])) for x in ("0", "1"))
check("Mackie MID FREQ sweeps the mid down to ~100 Hz", sw_lo[100] > 10.0 and sw_lo[2500] < 3.0, f"{sw_lo[100]:+.1f} dB @100 Hz, {sw_lo[2500]:+.1f} dB @2.5 kHz")
check("Mackie MID FREQ sweeps the mid up to ~8 kHz", sw_hi[8000] > 10.0 and sw_hi[500] < 3.0, f"{sw_hi[8000]:+.1f} dB @8 kHz, {sw_hi[500]:+.1f} dB @500 Hz")
check("Mackie HI +18 dB @12 kHz (+-1.5 dB: the strip runs at 1x since beta17, bilinear warping)", abs(hs[12000] - 18.2) < 1.5, f"{hs[12000]:+.1f} dB")

# Sherman resonance: no self-oscillation at or below 1.5 kHz, oscillation high up
rs = run([build("reso", ["test/reso.c", "dsp/sherman.c"])])
rows = re.findall(r"^\s*(\d\.\d)\s+((?:\S+\s*){7})$", rs, re.M)
low_osc = any("OSC" in row[1].split()[:4] for row in rows)
high_osc = any(row[1].split()[6] == "OSC" for row in rows)
check("Sherman: no sub/low self-oscillation (<=1.5 kHz)", not low_osc, "zelfoscillatie laag" if low_osc else "geen")
check("Sherman: self-oscillates at 8 kHz", high_osc, "ja" if high_osc else "nee")

# Sherman model aliasing vs 8x reference
al = build("alias", ["test/alias.c", "dsp/sherman.c"])
worst_all = -200.0
for cfg in (["11", "0.40", "0.5", "0.5"], ["2", "0.30", "0.5", "0.5"], ["0", "0.75", "0.6", "0.5"]):
    binf = os.path.join(B, "al_" + "_".join(cfg) + ".bin")
    run([al, *cfg, binf])
    o = run([sys.executable, "test/alias_an.py", binf])
    worst_all = max(worst_all, float(re.search(r"worst model-only component (-?\d+\.\d)", o).group(1)))
check("Sherman model-only aliasing", worst_all < -45.0, f"{worst_all:.1f} dB")

# every mapped CC audible, channel-mode CCs ignored
o = run([build("ccmap", ["test/ccmap.c", *DSP])])
dead = int(re.search(r"(\d+) van \d+ CC's zonder effect", o).group(1))
react = o.count("reageert!")
check("MIDI: every mapped CC has an effect", dead == 0, f"{dead} zonder effect")
check("MIDI: CC 120-127 ignored", react == 0, f"{react} reageren")

# offline render smoke test: triggers detected, no NaN
os.makedirs(os.path.join(B, "out"), exist_ok=True)
o = run([build("render", ["host/render.c", *DSP]), os.path.join(B, "out")])
mp = re.search(r"pulses: sent (\d+) detected (\d+)", o)
check("trigger: all pulses detected", mp and mp.group(1) == mp.group(2), mp.group(0) if mp else "geen output")

# device-facing behaviour: boot grace, AUDIO mode, 48 kHz, 12-control bank
o = run([build("device", ["test/device.c", *DSP])])
v = dict((k, float(x)) for k, x in re.findall(r"^(\w+) ([-\d.]+)$", o, re.M))
check("boot grace: silent for 3 s in trigger mode", v["grace_dry_max_err"] < 1e-6, f"{v['grace_dry_max_err']:.2e}")
check("boot grace: processing after the grace", v["after_grace_processed"] > 0.05, f"{v['after_grace_processed']:.3f}")
check("48 kHz: all 7 pulses after the grace detected", v["triggers_48k"] == 7, f"{v['triggers_48k']:.0f}")
check("AUDIO mode: silence in = silence out (909 off)", v["audio_mode_silence"] < 1e-4, f"{v['audio_mode_silence']:.2e}")
check("AUDIO mode: input reaches the output", v["audio_mode_sine_out"] > 0.02, f"{v['audio_mode_sine_out']:.3f}")
check("device bank: ENV>F1 at 0.5 is exactly 0", v["dev_env_zero"] == 0.0, f"{v['dev_env_zero']}")
check("device bank: HARM switch top = x16 (index 11)", v["dev_harm_max"] == 11, f"{v['dev_harm_max']:.0f}")
check("device bank: NaN control falls back to default", abs(v["dev_nan_default"] - 0.333) < 1e-3, f"{v['dev_nan_default']}")
check("device bank: INPUT switch top = AUDIO+909", v["dev_mode_a909"] == 2, f"{v['dev_mode_a909']:.0f}")
check("device bank: Sherman cutoff ceiling 8 kHz (CPU)", v["dev_fmax"] <= 8000, f"{v['dev_fmax']:.0f} Hz")
check("device bank: CC 106 cannot lift the pedal ceiling", v["dev_fmax_after_cc106"] <= 8000, f"{v['dev_fmax_after_cc106']:.0f} Hz")
check("device bank: moving one knob keeps MIDI-set values", abs(v["dev_midi_tune_kept"] - 1.0) < 1e-6, f"{v['dev_midi_tune_kept']}")
check("state fits the 65,536-byte native ring", v["state_bytes"] < 65536, f"{v['state_bytes']:.0f} bytes")

# presets (fase C): a CC snapshot reproduces the sound bit for bit
o = run([build("preset", ["test/preset.c", *DSP])])
v = {k: int(x) for k, x in re.findall(r"^(\w+) (-?\d+)$", o, re.M)}
check("preset: save writes a versioned CC snapshot", v["save_bytes"] == 122 and v["load_rc"] == 0,
      f"{v['save_bytes']} bytes, load {v['load_rc']}")
check("preset: loading a slot reproduces the sound bit for bit", v["identical"] == 1, v["identical"])
check("preset: parameters the preset never set keep their value", v["unset_kept"] == 1, v["unset_kept"])
check("preset: loading a slot overrides changed parameters", v["restored"] == 1, v["restored"])
check("preset: PC 1-8 on channel 16 select the slots, nothing else is taken over", v["pc_map"] == 1, v["pc_map"])
check("preset: short, wrong-version and empty slots are refused",
      v["reject_short"] == v["reject_version"] == v["reject_empty"] == -1 and v["unchanged"] == 1,
      f"{v['reject_short']}/{v['reject_version']}/{v['reject_empty']}, chain {v['unchanged']}")

# kit mix levels against the BD (909 style): the kick leads
o = run([build("kitlevel", ["test/kitlevel.c", *DSP])])
L = {m[0]: (float(m[1]), float(m[2])) for m in re.findall(r"lvl (\w+) peak_rel (\S+) k_rel (\S+)", o)}
check("kit levels: every voice peaks >= 1 dB and >= 4 dB (K-loudness) under the BD",
      len(L) == 12 and all(p <= -1.0 and k <= -4.0 for n, (p, k) in L.items() if n != "BD"),
      " ".join(f"{n} {k:+.0f}" for n, (p, k) in L.items() if n != "BD"))
check("kit levels: hats and cymbals well under the snare (K-loudness)",
      all(L[n][1] < L["SD"][1] - 6 for n in ("CH", "OH", "CRASH", "RIDE")), f"SD {L['SD'][1]:+.1f}")

# euclidean sequencer (dsp/seq.c)
o = run([build("seqtest", ["test/seq.c", *DSP])])
P = dict(re.findall(r"^(e\w+) ([xX.]+)$", o, re.M))
v = dict(re.findall(r"([a-z]\w*) (\d+)(?=\s)", o))
check("seq: euclid E(3,8) tresillo, E(5,8) cinquillo, E(4,16) four on the floor, E(7,12)",
      P["e3_8"] == "x..x..x." and P["e5_8"] == "x.x.xx.x" and P["e4_16"] == "x...x...x...x..." and P["e7_12"] == "x.x.x.xx.x.x",
      f"{P['e3_8']} {P['e5_8']} {P['e7_12']}")
check("seq: rotation moves the pattern right", P["e3_8_r2"] == "x.x..x..", P["e3_8_r2"])
check("seq: accents spread over the hits", P["e4_16_a2"] == "X...x...X...x..." and P["e8_16_a4"] == "X.x.X.x.X.x.X.x.", f"{P['e4_16_a2']} {P['e8_16_a4']}")
check("seq: 0 hits silent, hits > length = every step", P["e0_8"] == "........" and P["e9_8"] == "xxxxxxxx", f"{P['e0_8']} {P['e9_8']}")
check("seq: length per track = polymeter (3 against 4 meet every 12)", v["poly_both"] == "2" and v["first_again"] == "12", f"{v['poly_both']} x, again at {v['first_again']}")
check("seq: MIDI clock 96 clocks = 16 steps = 4 BD hits; stop and switch-off halt it",
      "midi_pulses 16 bd_hits 4" in o and "stopped_pulses 0" in o and "midi_off_pulses 0" in o, "16 / 4 / 0 / 0")
A = {m[0]: dict(zip(("kind", "steps", "bd", "bpm", "res"), map(int, m[1:]))) for m in re.findall(r"auto_(\w+) kind (\d+) steps (\d+) bd (\d+) bpm (\d+) res (-?\d+)", o)}
def near(a, b, tol): return abs(a - b) <= tol
check("seq AUTO: analog clock (16ths) = clock, a step per edge, no BD, 120 BPM",
      A["clock16"]["kind"] == 2 and A["clock16"]["bd"] == 0 and near(A["clock16"]["steps"], 16, 1) and near(A["clock16"]["bpm"], 120, 2), str(A["clock16"]))
check("seq AUTO: DIN sync 24 ppqn = clock, a step per 6 pulses, 120 BPM",
      A["clock24"]["kind"] == 2 and A["clock24"]["res"] == -6 and A["clock24"]["bd"] == 0 and near(A["clock24"]["steps"], 16, 1) and near(A["clock24"]["bpm"], 120, 2), str(A["clock24"]))
check("seq AUTO: trigger on the quarters = trigger: plays the BD, 4 steps per trigger, 120 BPM",
      A["trigger"]["kind"] == 1 and A["trigger"]["bd"] == 4 and A["trigger"]["res"] == 4 and near(A["trigger"]["steps"], 16, 3) and near(A["trigger"]["bpm"], 120, 2), str(A["trigger"]))
check("seq AUTO: trigger on the 16ths = a step per trigger",
      A["trigger16"]["kind"] == 1 and A["trigger16"]["res"] == 1 and near(A["trigger16"]["steps"], 16, 1), str(A["trigger16"]))
check("seq AUTO: a 909 kick (audio) on the quarters = audio: plays the BD, 16ths in between, 120 BPM",
      A["audio"]["kind"] == 0 and A["audio"]["bd"] == 4 and A["audio"]["res"] == 4 and near(A["audio"]["steps"], 16, 3) and near(A["audio"]["bpm"], 120, 2), str(A["audio"]))
check("seq AUTO: an inverted analog clock counts once per pulse, like the upright one",
      A["clockinv"]["kind"] == 2 and A["clockinv"]["bd"] == 0 and near(A["clockinv"]["steps"], 16, 1), str(A["clockinv"]))
check("seq AUTO: a weak inverted sync pulse (-58 dBFS, RD-6 style) is seen at TRIG SENS max, a step per pulse",
      near(A["syncweak"]["steps"], 16, 1), str(A["syncweak"]))
check("seq: manual PULS = a step per edge, PULS 24 = a step per 6, no BD from pulses",
      "puls1_pulses 48 puls1_trigs 0" in o and "puls24_pulses 8 puls24_trigs 0" in o, " / ".join(re.findall(r"puls\d+_pulses \d+ puls\d+_trigs \d+", o)))
check("seq: kick x4 = 16ths at a quarter of the kick period", "x4_at 6000 12000 18000" in o, re.search(r"x4_at [\d ]+", o).group(0))
check("seq: an early kick skips unplayed 16ths (bar stays on the kick)", "early_pos 5" in o, re.search(r"early_pos \d+", o).group(0))
check("seq: MIDI out queues every step (BD + CH accented on step 1), off = nothing", "mo_queued 1 mo_hits 65 mo_acc 64" in o and "mo_off_queued 1" in o,
      re.search(r"mo_queued.*", o).group(0))
check("seq: MIDI in channel 10: note 36 = BD, 38 = SD (not the BD), other channels any note = BD", "ch10_bd 1 ch10_sd 0 ch1_any 1 sd_env 1" in o, re.search(r"ch10_bd.*", o).group(0))
check("seq: the tracks play the 909 kit (step 1 = BD + CH, no SD)", "seq_kit bd 1 ch 1 sd 0" in o, re.search(r"seq_kit.*", o).group(0))
check("seq: standard pattern has the toms off", "def_toms 0 0 0" in o, re.search(r"def_toms.*", o).group(0))
check("seq: CC 32-63 on channel 10 = kit voices, elsewhere = tracks (only those stored)", "cc32_split 1 1" in o, re.search(r"cc32_split.*", o).group(0))
check("seq: accented step louder than a normal one", float(re.search(r"acc_vtrig ([\d.]+)", o).group(1)) > float(re.search(r"normal_vtrig ([\d.]+)", o).group(1)),
      re.search(r"acc_vtrig.*", o).group(0))
check("seq: presets keep the patterns and clock settings", "preset_pattern 1" in o, "")

# vector UI (ui/vec.c): bounds, boot screen layout and build-up, font coverage, beam profile
o = run([build("vectest", ["test/vec.c", "ui/vec.c"])])
check("vec: no writes outside the 320x240 window", "guard 1" in o, re.search(r"guard \d", o).group(0))
n, x0, x1, y0, y1 = map(int, re.search(r"title (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)", o).groups())
check("vec boot: title centred (+-3 px)", abs((x0 + x1) / 2 - 160) <= 3, f"centre {(x0 + x1) / 2:.1f}")
check("vec boot: title inside 12 px margins", x0 >= 12 and x1 <= 307, f"x {x0}..{x1}")
bu = [(int(a), int(b)) for a, b in re.findall(r"(\d+):(\d+)", re.search(r"build(.*)", o).group(1))]
pre = max(c for t_, c in bu if t_ <= 500); peak = max(c for _, c in bu)
grow = all(b2 >= b1 - 2 for (t1, b1), (t2, b2) in zip(bu, bu[1:]) if t2 <= 1800)
check("vec boot: title not visible before the beam starts", pre <= 10, f"{pre} px")
check("vec boot: title builds up monotonically until 1.8 s", grow, "ok" if grow else "daalt")
check("vec boot: finished title stays (>= 97% of peak)", bu[-1][1] >= 0.97 * peak, f"{bu[-1][1]}/{peak}")
check("vec boot: deterministic in t", "deterministic 1" in o, "")
check("vec font: all UI characters present, unknown rejected", "glyphs 1 1 0" in o, re.search(r"glyphs.*", o).group(0))
prof = list(map(int, re.search(r"profile (.*)", o).group(1).split()))
check("vec beam: symmetric core with glow, < 4 px wide", prof == prof[::-1] and prof[0] == 0 and max(prof) == 31,
      " ".join(map(str, prof)))
# HARDCORE UI (ui/hcui.c): parameters round-trip through the chain, gestures, drawing bounds
o = run([build("uitest", ["test/ui.c", "ui/hcui.c", "ui/vec.c", *DSP])])
m = re.search(r"params (\d+) unstable (\d+) inexact (\d+) glyphs_missing (\d+)", o)
check("ui: every parameter stable through the chain", m.group(2) == "0", f"{m.group(1)} parameters, {m.group(2)} instabiel")
check("ui: continuous parameters exact for all 128 CC values", m.group(3) == "0", m.group(3))
check("ui: every label and value has vector glyphs", m.group(4) == "0", m.group(4))
g = dict(re.findall(r"(\w+) (-?\d+)", re.search(r"gestures (.*)", o).group(1)))
check("ui: A turn slow = 1/count, quick turn accelerates to 2 and 4", g["slow"] == "5" and g["fast"] == "32", f"5 langzaam -> {g['slow']}, 12 snel -> {g['fast']}")
check("ui: B press = B to the next parameter, no value change", g["press_nochange"] == "1", g["press_nochange"])
check("ui: KLANK: A and B turn pick the block (wraps over 5)", g["blk"] == "1" and g["wrap"] == "4", f"{g['blk']} / {g['wrap']}")
q = dict(re.findall(r"(\w+) (\d+)", re.search(r"sequi .*", o).group(0)))
check("ui: home is the sequencer; A = HITS, B = LENGTE", q["home"] == "1" and q["hits"] == "1" and q["len"] == "1", f"{q['hits']}/{q['len']}")
check("ui: sequencer: A press = next track (wraps), B press = ROT", q["trk"] == "1" and q["wrap"] == "0" and q["rot"] == "1", f"{q['trk']}/{q['wrap']}/{q['rot']}")
check("ui: A hold on home stays home, B hold = KLANK", q["stay"] == "1" and q["kit"] == "1", f"{q['stay']}/{q['kit']}")
check("ui: B hold opens the block (A on control 1, B on 2), B turns HI", g["open"] == "1" and g["hi"] == "1", f"{g['open']}/{g['hi']}")
check("ui: MACKIE = 6 controls on one page; A press walks over pages; A hold back, again = home", g["page2"] == "1" and g["backkit"] == "1" and g["home"] == "1", f"{g['page2']}{g['backkit']}{g['home']}")
check("ui: A+B press = bypass, A+B hold does not toggle", g["bypass"] == "1" and g["bypass_long"] == "1", f"{g['bypass']}/{g['bypass_long']}")
check("ui: A+B hold opens the preset screen, it stays open after release", g["preset_open"] == "1" and g["preset_stays"] == "1", f"{g['preset_open']}/{g['preset_stays']}")
check("ui: preset screen: A turn picks the slot", g["preset_slot"] == "3", f"slot 1 + 2 = {g['preset_slot']}")
check("ui: preset screen: B press saves once and closes", g["preset_save"] == "1" and g["preset_closed"] == "1", f"{g['preset_save']}/{g['preset_closed']}")
check("ui: preset screen: A press loads once", g["preset_load"] == "1", g["preset_load"])
check("ui: preset screen: A hold and 8 s idle close it without saving or loading", g["preset_cancel"] == "1" and g["preset_idle"] == "1", f"{g['preset_cancel']}/{g['preset_idle']}")
check("ui: A+B short is still bypass, not presets", g["preset_short"] == "1", g["preset_short"])
m = re.search(r"draw screens (\d+) outside (\d+)", o)
check("ui: all screens 16/32 bit, landscape/portrait/turned, inside the buffer", m.group(2) == "0", f"{m.group(1)} schermen")
m2 = re.search(r"rotated_diff (\d+)", o)
check("ui: turned panel (quarter turn clockwise) shows exactly the picture, both panel shapes", m2 and m2.group(1) == "0", m2 and m2.group(1))

# robustness: one invalid input sample (NaN / inf / 3e38) must not poison the chain
bi = build("badin", ["test/badin.c", *DSP])
o = run([bi])
ref = float(re.search(r"ref rms ([\d.]+)", o).group(1))
for nm in ("nan", "inf", "huge"):
    m = re.search(nm + r" rms ([\d.]+) nonfinite (\d+)", o)
    r, nf = float(m.group(1)), int(m.group(2))
    check(f"input: one {nm} sample does not poison the chain", nf == 0 and ref > 0 and abs(r / ref - 1) < 0.1,
          f"{nf} non-finite, rms after {r:.4f} vs {ref:.4f}")

# freestanding for the pedal: RV32 build without libm/libc and without writable statics
import shutil
if shutil.which("clang") and shutil.which("llvm-objdump"):
    for src, allowed in (("ui/vec.c", set()), ("ui/hcui.c", {"chain_midi"})):
        obj = os.path.join(B, os.path.basename(src) + ".rv.o")
        subprocess.run(["clang", "--target=riscv32-unknown-elf", "-march=rv32imafdc", "-mabi=ilp32d", "-O2",
                        "-ffreestanding", "-fno-builtin", "-nostdlib", "-msmall-data-limit=0", "-Werror", "-Wall", "-Wextra", "-c",
                        src, "-o", obj], cwd=ROOT, check=True)
        hdr = run(["llvm-objdump", "-h", obj])
        writable = [l.split()[1] for l in hdr.splitlines() if re.search(r"\.(s?data|s?bss)\b", l) and int(l.split()[2], 16) > 0]
        und = [s for s in run(["llvm-nm", "-u", obj]).split() if s not in allowed and s not in ("U",)]
        und = [s for s in und if not s.startswith("vec_")]
        check(f"{src} RV32: freestanding, no writable statics", not writable and not und,
              f"writable={writable} undefined={und}")

# stack: the audio can run on the small interrupt stack (docs/eigen-firmware.md), so no
# DSP function may keep a big buffer on the stack (beta5 had 1.6 KB in mc_build)
if shutil.which("clang"):
    worst = []
    for src in DSP:
        obj = os.path.join(B, os.path.basename(src) + ".su.o")
        subprocess.run(["clang", "--target=riscv32-unknown-elf", "-march=rv32imafdc", "-mabi=ilp32d", "-O2",
                        "-ffreestanding", "-fno-builtin", "-nostdlib", "-msmall-data-limit=0", "-fstack-usage", "-c",
                        src, "-o", obj], cwd=ROOT, check=True)
        for line in open(obj[:-2] + ".su"):
            f = line.split("\t"); worst.append((int(f[1]), f[0].split(":")[-1]))
    big = max(worst)
    check("dsp RV32: largest stack frame <= 512 B", big[0] <= 512, f"{big[1]} {big[0]} B")

print(f"\n{len(fails)} failure(s)" + (": " + ", ".join(fails) if fails else ""))
sys.exit(1 if fails else 0)
