# NanoHardcore 909 Kit V2 — for integrating agents

**Branch:** `feature/909-kit-v2-xg-midi-choke`  
**Upstream:** https://github.com/Plieuw/nanohardcore  

## What this is

Complete **TR-909-style channel-10 drum kit** as simplified **component DSP** (no samples).

- **V2 shared core:** 2 master oscillators + polyrhythmic divider taps + 1 LFSR noise  
- **909 soul** via filters, envelopes, XOR mix (not duplicate osc banks)  
- **Roland/GM notes** on channel 10  
- **Yamaha XG** CCs 71–75 + drum NRPNs (0x14–0x1A)  
- **HH exclusive choke:** closed ↔ open (notes 42/44 ↔ 46)

Use alongside **kit V1** for hardware A/B of the two sound sets.

## Apply / push

```bash
git clone https://github.com/Plieuw/nanohardcore.git
cd nanohardcore
git checkout -b feature/909-kit-v2-xg-midi-choke
git apply 0001-dsp-HH-exclusive-choke-GM-ch10-notes-Yamaha-XG-CCs-N.patch
make render
git add -A
git commit -m "dsp: 909 kit V2 — shared core, HH choke, GM notes, XG CC/NRPN"
git push -u origin feature/909-kit-v2-xg-midi-choke
```

Sandbox could not push (no GitHub credentials).

## Notes (GM / Roland ch10)

| Note | Voice |
|------|--------|
| 35/36 | BD |
| 37 | Rim |
| 38/40 | SD |
| 39 | Clap |
| 41/43 | Low tom |
| 42/44 | Closed / Pedal HH (chokes open) |
| 45/47 | Mid tom |
| 46 | Open HH (chokes closed) |
| 48/50 | High tom |
| 49 | Crash |
| 51 | Ride |
| 56 | Cowbell |

## XG CCs (channel)

| CC | XG | Kit |
|----|-----|-----|
| 71 | Harmonic Content | tone / snappy |
| 72 | Release | HH/cym decay |
| 73 | Attack | BD attack |
| 74 | Brightness | tune / tone |
| 75 | Decay | BD/SD/toms decay |

## XG NRPN drums

`CC99=MSB`, `CC98=note#`, `CC6=value`  
MSB 0x14 cutoff · 0x15 resonance · 0x17 decay · 0x18 pitch/tune · 0x1A level

## Local CCs (still valid)

BD 20–23 · SD 32–35 · Rim 44–47 · Clap 48–51 · Toms 52–59 + **43** (hi level) · HH 60–63 · Cym 64–67 · CB 68–70

## Files

`dsp/metal909.* hh909.* cym909.* cb909.* sd909.* tom909.* clap909.* rs909.* chain.*` + `Makefile`

## Status

`make render` passes on host.
