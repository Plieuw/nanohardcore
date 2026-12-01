# nanohardcore — 909 → Sherman → Mackie op de Livtra NanoCore

**Demo's en uitleg:** https://plieuw.github.io/nanohardcore/

Werk je hier (als mens of agent) aan mee: lees eerst [`AGENTS.md`](AGENTS.md).

```
make render   # demo's renderen naar out/
make test     # regressiepoort: faalt als een gemeten eigenschap uit deze README wegdrijft (ook in CI)
make rv       # RV32IMAFDC-build + instructietelling in Unicorn (clang, ld.lld, pip install unicorn pyelftools)
make ui       # vector-UI: frames van het opstartscherm naar out/vec/
```

Een eigen effectketen voor de Livtra NanoCore (RV32IMAFDC, float32, 48 kHz op de pedal met firmware 1.2):

```
ingang (trigger-puls of drumgeluid) ─► transient-detector ─► TR-909 bassdrum
                                                              │ (+ optioneel dry "thru")
                                                              ▼
                                   Sherman-stijl dual switched-capacitor filter
                                                              ▼
                                   Mackie 1202-VLZ PRO kanaal → main out (gain-distortion)
```

## Wat is waarop gebaseerd

| Blok | Bron | Niveau |
|---|---|---|
| 909 BD | TR-909 Service Notes, voicing board, BASS DRUM + metingen van echte units | Componentniveau: C9/R21/D7-pitchenvelope, TUNE-pot VR2, IC12-CV-som (R26/R27/R28), driehoek-VCO IC13a/b (C14, R59, Schmitt R49/R50), diode-shaper R52 + D10/D11 (opgelost met Shockley-vergelijking, als tabel), Q12-VCA met verzadiging, ENV1 C8/VR5, attack-tak Q8/Q9 (Sallen-Key uit R16/R7/C3/C4) + ruis R46/C13, ENV2 C12. Gekalibreerd (`CAL_*`) op gemeten units: zie hieronder |
| Sherman | LTC1060-datasheet, Filterbank-handleiding, reviews | Mechanisme: klokgestuurde sampled-data SVF met **vaste** coëfficiënt (f0 = fclk/50), ingang gesampled op de klokflanken (zonder anti-alias), sample-and-hold-uitgang, clock-feedthrough, HARMONICS als deler op één snelle masterklok, niet-50%-duty bij oneven delers |
| Mackie | 1202-VLZ PRO main board 990-217-00 rev B, sheet 1 | Alles uit het schema, 2× oversampled: preamp (instrumentatieversterker Q5/Q1 + U7A/U7B, R641/R642 5k11, U11A ×0,511) met afzonderlijke railclipping per poot; **LO CUT (U13A) en EQ (U27B) als echte circuitsimulatie** (nodale analyse, trapezium, exacte toestandsruimte over de condensatoren); GAIN-trap U40A met R565/R605/R570/R555; clippunten op U27B, U40A en de main mix |

Kalibratieconstanten die niet uit een tekening volgen, zijn in de code gemarkeerd met `CAL`.

### 909: gekalibreerd op echte units
De componenten uit het schema voorspellen een rustpitch van ~54–56 Hz. Echte units zakken lager (47 Hz op het gehoor, 49–53 Hz gemeten). Het model is gefit op:
- rust ~47 Hz, met een staart die nog naar ~46 Hz zakt;
- ~230 Hz op 5 ms en ~160 Hz op 10 ms (TUNE midden);
- TUNE hoog: ~166 Hz op 20 ms en ~111 Hz op 40 ms;
- een body die 50–80 ms op vol niveau blijft staan (verzadiging in Q12/IC11a).

Resultaat (`test/fit909.c`): 231 Hz @5 ms · 163 Hz @10 ms · 47 Hz @80 ms. TUNE max: 184 Hz @20 ms · 115 Hz @40 ms. Hold: 43 ms (decay 0,5) tot 84 ms (decay 0,7).
De Mackie is teruggebracht tot GAIN, EQ en VOLUME. LOW CUT, de kanaal-GAIN, PAN, MUTE, OUT, LINE en AUTO LVL zijn weg (ook via MIDI) en staan vast op hun standaard: low cut uit, kanaal-GAIN op unity, auto level aan.

### Sherman: waar de "harmonics" vandaan komen
- Filter 1 klokt op master/2 en filter 2 op master/D2, met D2 ∈ {2,3,4,6,8,10,12,14,16,18,32}. Dat geeft de ratio's 1, 1.5, 2 … 16 uit de handleiding.
- Beide klokken komen uit dezelfde mastertelling (integer + fractie), dus samenvallende flanken vallen bitexact samen. Filter 2 neemt het sample vóór filter 1 zijn uitgang bijwerkt.
- De klokfluit wordt alleen hoorbaar als de klok zelf in het audiogebied zakt (vol onder 8 kHz klok, weg boven 20 kHz). Bij 50:1 is dat cutoff < ~400 Hz: het onderste stuk van de lowpass. In HARMONICS-modus bepaalt de snelle klok van filter 1 dat, omdat de gedeelde klok van filter 2 uit dezelfde master komt.
- **INPUT (gain/overdrive):** geen openbaar schema, dus de structuur volgt het gedocumenteerde gedrag:
  1. gain −20…+40 dB (unity bij CC 24 ≈ 42);
  2. HI-schakelaar cut/flat/boost (CC 120);
  3. asymmetrische triode-achtige trap: schoon bij laag niveau, de asymmetrie groeit met de drive, en bij hard aansturen verschuift de bias (gridstroom);
  4. LIMIT (CC 121, −6 dB naar de filters);
  5. de LTC1060-integratoren op ±5 V, die bij veel input de resonantie wegduwen.

  | INPUT | THD (200 Hz, 1 V) | resonantiepiek (reso 0,9) |
  |---|---|---|
  | −20 dB | 0,0% | +46 dB |
  | −8 dB | 0,7% | +40 dB |
  | −2 dB | 2,5% | — |
  | +4 dB | 8% | +30 dB |
  | +10 dB | 26% | — |
  | +16 dB | 37% | +15 dB |
  | +28 dB | 44% | +1 dB |

  Met LIMIT aan blijft er bij volle drive nog +14 dB resonantie over.

  **OVER-zone (bovenste 40% van INPUT):** een tweede, harde railclip achter de buistrap (tot +26 dB extra, rail 4 V, dus de LTC1060 clipt mee). De bias-verschuiving is begrensd, zodat hij het signaal niet dichtknijpt.

  **Laatste stuk (80–100%): rectify.** Een gelijkrichter vóór de drivetrappen gaat traploos over van normaal, via halfgolf (90%), naar dubbelzijdig (100%). De DC verdwijnt via een koppelcondensator (8 Hz). Gemeten met een sinus van 200 Hz: bij 90% grondtoon +18 dB en octaaf +8 dB; bij 100% grondtoon −84 dB en octaaf +18 dB. Het octaaf gaat daarna door de buis- en de harde trap.

  De niveaus zijn `CAL` (VK_IN, OD_OUT, POS_SAT/NEG_SAT, BIAS_K/BIAS_MAX, HI_F, OVER_*, RECT_K0).
- **Filtertype sweepen (L-B-H, CC 27 / 31):** traploos LP → BP → HP, zoals de pot op de unit de drie uitgangen mengt. Correctie (CC 28 / 85): naar links −B (BP eruit), naar rechts −B+LH (notch). Alle knoppen (L-B-H, correctie, cutoff, reso) glijden per sample met 12 ms, dus MIDI-stappen en blok-updates geven geen zipper. Gemeten (fc 1 kHz, reso 0,5, relatief t.o.v. LP-doorlaat):

  | stand | 100 Hz | 300 Hz | 1 kHz | 3 kHz | 8 kHz |
  |---|---|---|---|---|---|
  | LP | 0 | +0,8 | +16 | −16 | −34 |
  | LP/BP | −6 | −5 | +13 | −13 | −23 |
  | BP | −20 | −10 | +16 | −7 | −16 |
  | BP/HP | −26 | −15 | +13 | −2 | −4 |
  | HP | −40 | −20 | +16 | +3 | +1 |
  | notch (BP + correctie rechts) | 0 | 0 | −81 | +2 | +1 |

  De resonantiepiek blijft overal staan. In de tussenstanden is hij 3 dB lager, omdat LP en BP 90° uit fase zijn: hetzelfde als bij een mengpot.
- **Resonantie:** de RESO-pot stelt 1/Q logaritmisch in (bij de LTC1060 is Q een weerstandsverhouding), dus een beetje reso doet al veel: reso 0,2 → Q 2, 0,4 → Q 4, 0,6 → Q 7, 0,8 → Q 12, max → Q 20 (filter 1) of Q 33 (filter 2, die heeft meer resonantie). De knop alleen haalt nooit nul demping. Zelfoscillatie ontstaat pas door de Q-verhoging van de SC-integratoren bij hoge klokfrequenties (eindige op-amp-settling), dus alleen in het midden/hoog. Gemeten (oscilleert hij 1,5 s na een klik nog?):

  | reso | ≤ 1,5 kHz | 3 kHz | 5 kHz | 8 kHz |
  |---|---|---|---|---|
  | 0,6 | nee | nee | filter 2 | beide |
  | 0,8 | nee | filter 2 | beide | beide |
  | 1,0 | nee | beide | beide | beide |

  De amplitude van de oscillatie wordt begrensd door de ±5 V-integratoren ("tinny"), en veel input duwt hem weg. De constanten zijn `CAL` (Q1/Q2_MAX_DAMP, QE_FCLK, QE_AMT). Bij 100:1 ligt de klok 2× hoger, dus begint de oscillatie een octaaf lager.
- **ADSR (envelope):** één condensator die via A-, D- en R-weerstanden laadt en ontlaadt.
  - **Attack:** laadt naar een doel van 1,5 en de comparator stopt hem op 1,0. Daardoor de holle analoge curve.
  - **Gate:** komt van de input zelf, zoals de audio-trigger van de Sherman. Elke gedetecteerde hit zet de gate aan; die blijft hoog zolang de input boven het triggerniveau zit (minimaal CC 122, standaard 20 ms). Sustain blijft dus staan zolang er signaal is. MIDI-noten werken als gate (note on/off).
  - **Hertriggeren:** een trigger tijdens de attack verandert niets. Een lange attack slaat dus vanzelf elke 2e/3e trigger over (handleiding les 6; getest: 16 triggers op 125 ms met attack 200 ms → 8 envelopes).
  - **Tijden:** 2 ms tot 30 s (handleiding fig. 22). CC 5 maakt hem tot 4× sneller, zoals CC 5 op de unit.
  - **Diepte per filter, bipolair (CC 88 / CC 89), ten opzichte van de FREQ-stand:** CC 64 = exact 0. Rechts opent de envelope het filter vanaf FREQ omhoog: helemaal rechts tot de bovenkant (`fmax`, op de pedal 8 kHz), halverwege tot de helft van de resterende octaven. Links sluit hij het filter vanaf FREQ omlaag tot de onderkant van het FREQ-bereik (2 Hz). Zo is de volle diepte altijd bruikbaar, waar FREQ ook staat (wens van de eigenaar, 2026-11-29; daarvoor vast ±7 octaaf met een kwadratische curve, dat liep tegen het plafond aan of deed weinig). Getest in `test/envdepth.c`.
  - **Sync-modus:** in HARMONICS volgt filter 2 filter 1 en heeft CC 89 geen effect, net als op de hardware. In free-modus heeft elk filter zijn eigen diepte.
- De overdrive wordt op de klokmomenten berekend. Daardoor vouwen boventonen boven 22 kHz via de SC-klok terug, net als in de hardware. Gemeten: zonder deze stap week het spectrum onder 30 Hz tot 25 dB af van de 8×/16×-referentie.

## Bediening (MIDI CC, kanaal maakt niet uit)

CC 120–127 zijn in de MIDI-standaard kanaalmodusberichten (All Sound Off, Reset All Controllers, All Notes Off …) en worden genegeerd. Bipolaire knoppen: 64 = exact midden/nul.

**TR-909 bassdrum**

| CC | functie | bereik |
|---|---|---|
| 20 | TUNE (lengte van de pitch-sweep) | VR2 100k(A) |
| 21 | DECAY | VR5 1M(A), tot ~0,9 s |
| 22 | ATTACK (klik + ruis) | |
| 23 | LEVEL | VR4 |
| 14 | ACCENT (niveau) | schaalt de accentspanning |
| 15 | accentbron | 0–63 = sterkte van de hit / velocity, 64–127 = altijd vol |
| 16 | pitch-trim (mod) | ±12 halve tonen, 64 = origineel |
| 17 | sweep-diepte (mod) | 0…2×, 64 = origineel |
| note-on | trigger + gate | velocity = accent |

**Sherman**

| CC | functie |
|---|---|
| 24 | INPUT (−20…+40 dB; 60–100% OVER-trap, 80–100% rectify) |
| 80 / 81 | HI cut/flat/boost · LIMIT |
| 25 / 29 | FREQ 1 / FREQ 2 |
| 26 / 30 | RESO 1 / RESO 2 |
| 27 / 31 | L-B-H 1 / 2 (LP → BP → HP, traploos) |
| 28 / 85 | CORRECTIE 1 / 2 (−B … −B+LH) |
| 86 | HARMONICS (0 = free, 1…11 = 1, 1.5, 2, 3, 4, 5, 6, 7, 8, 9, 16) |
| 87 | PAR ↔ SER |
| 88 / 89 | ADSR → filter 1 / 2 (bipolair) |
| 102–105 | ADSR A / D / S / R |
| 5 | ADSR-snelheid (127 = normaal, 0 = 4× sneller) |
| 82 | minimale gate |
| 90 | clock bleed |
| 106 | klokratio 50:1 / 100:1 |

**Mackie 1202-VLZ PRO channelstrip**

| CC | functie |
|---|---|
| 107 | GAIN (= TRIM, −15…+45 dB; de drive) |
| 109 / 110 / 111 | EQ LOW / MID / HI (±15 / ±13 / ±15 dB, 64 = vlak) |
| 9 | MID FREQ (~100 Hz…8 kHz, 93 = 2,5 kHz zoals de vaste mid van de 1202) |
| 113 | VOLUME (= MAIN MIX, unity bij ~96) |

**Keten**

| CC | functie |
|---|---|
| 114 | triggergevoeligheid (−20…−75 dBFS; pulsen van beide polariteiten) |
| 115 | hold-off (15…265 ms) |
| 116 | thru (dry input in de Sherman) |

Getest (`test/ccmap.c`): elk van de 47 CC's verandert de output aantoonbaar; CC 120–127 doen niets.

**Presets (fase C):** er zijn 8 eigen slots in RAM. **A+B lang** opent het presetscherm: A draaien = slot 1…8 (gevulde slots zijn gearceerd), **A kort = laden**, **B kort = bewaren**, A lang, A+B of 8 s niets = terug zonder iets te doen. Een preset is de hele klank: wat nooit is aangeraakt, gaat mee als de waarde die de UI toont. De statusmelding bevestigt wat er gebeurd is. Programmawissel 1…8 op kanaal 16 kan een slot terugladen, maar `NC_PRESET_PC_TAKEOVER` staat standaard **uit**; zo blijft de Livtra-programmawissel intact. De bank is vluchtig: na uitschakelen zijn de slots leeg. Flash-opslag en PC-overname blijven uit totdat de native opslagindeling veilig is vastgesteld met een echte `P R E`-dump. `test/preset.c` controleert de bit-exacte round-trip en ongeldige/leeg-slot-afhandeling.

De bank staat nu nog in **RAM**, dus na uitzetten leeg. Opslaan naar de flash moet via de native presetopslag (journaal, CRC, en het preset blijft dan ook in de Livtra-editor geldig); daarvoor moet eerst de native presetindeling uit een echte `P R E`-dump bekend zijn — zie [`docs/eigen-firmware.md`](docs/eigen-firmware.md), fase C.


**Gain staging Mackie:** de Sherman levert nominaal lijnniveau aan de Mackie (CC 118). TRIM staat standaard op 0 dB (CC 107 = 32), dus schoon. De eerste stap die clipt is U40A: de GAIN-versterker draait ~11,5 dB heet en de mixbus haalt dat later terug. Die clipt bij ~+14 dB TRIM (CC 107 ≈ 61). Auto level (CC 119) trekt het uitgangsniveau omlaag met de TRIM mee tot dat punt, zoals je met MAIN op een echte tafel zou doen. Daarboven voegt TRIM alleen overdrive toe, geen volume. Gemeten crestfactor per kick: 8,1 dB schoon → 7,0 (+14) → 4,4 (+19) → 2,8 (+24) → ~2 dB vanaf +28 dB.

**Trigger:** de onset-detector vergelijkt het vermogen over 1 ms met dat over 30 ms (factor 3). De piek in de eerste 1,5 ms bepaalt de 909-ACCENT. Latentie: ~1,5–3 ms. Bij een basdrum die over een nagalmende tom heen valt is dat ~7 ms. Een schone trigger-puls is het strakst.

## Euclidische sequencer (thuisscherm)

8 sporen (BD SD LT MT HT CP CH OH). Nu speelt alleen de BD; de andere stemmen komen met de 909-kit. Per spoor:
- **LENGTE** 1…32 stappen. Sporen met een andere lengte lopen polymetrisch.
- **HITS**: het aantal slagen, zo gelijk mogelijk verdeeld (Bjorklund).
- **ROTATIE**: schuift het patroon naar rechts.
- **ACCENT**: het aantal accenten, euclidisch verdeeld over de slagen. Een gewone slag speelt de BD op accentniveau 0,45; een accent op 0,45 + 0,55 × ACCENT (CC 14).

De standaardpatronen zijn 909-house/techno: BD vier op de vloer, SD/CP backbeat, CH achtsten met accent op de tel, OH offbeat.

**Klok, geen eigen tempo.** De sequencer loopt op de ingang en/of MIDI-klok (24 ppqn, een stap per 6 klokken; Start = stap 1, Stop = stil). Beide mogen tegelijk aan.

**De ingang herkent zelf wat erop zit (AUTO, standaard).** Per gebeurtenis kijkt hij naar de golfvorm:
- **KLOK**: een blokgolf (de piek valt binnen 0,4 ms na de flank) die een flink deel van zijn periode hoog blijft (≥ 25 % of ≥ 20 ms). Elke stijgende flank telt; een klok speelt nooit zelf de BD.
- **TRIGGER**: dezelfde scherpe flank, maar kort (een paar ms). Een drumslag: speelt de BD (accent uit het niveau) en zet de sequencer verder, direct op de flank.
- **AUDIO**: alles wat langer naar zijn piek klimt, zoals de BD-uitgang van een drumcomputer. De drumdetector vindt hem; hij speelt de BD en zet de sequencer verder.

De soort is een stemming over de laatste 4 gebeurtenissen, dus één afwijkende puls verandert niets. Zolang er nog geen stemming is, speelt een korte puls zijn BD aan het eind van de puls, een paar ms laat.

**De resolutie volgt uit het tempo.** De mediaan van de laatste 3 intervallen wordt gelezen als de zestiende die tussen 80 en 160 BPM valt:

| interval | lezing |
|---|---|
| ~10–31 ms | 24 ppqn (DIN sync): een stap per 6 pulsen |
| 83–188 ms | een stap per gebeurtenis |
| 188–375 ms | achtsten: 2 stappen per gebeurtenis |
| 375–750 ms | kwarten: 4 stappen per gebeurtenis |

De zestienden tussen twee gebeurtenissen volgen op een vierde (of helft) van het laatste interval. Komt de volgende gebeurtenis eerder, dan worden de nog niet gespeelde stappen stil overgeslagen: de maat blijft op de tel.

**Handmatige standen:** PULS (een stap per flank), PULS 24, AUDIO X1 en AUDIO X4.

| CC | functie |
|---|---|
| 32–39 | LENGTE spoor 1–8 (1…32); op kanaal 10 zijn 32–63 de kitklanken |
| 40–47 | HITS spoor 1–8 (0…lengte) |
| 48–55 | ROTATIE spoor 1–8 |
| 56–63 | ACCENT spoor 1–8 (0…hits) |
| 76 | KLOK INGANG (≥ 64 aan) |
| 77 | KLOK MIDI (≥ 64 aan) |
| 78 | INGANG>BD: de ingang speelt zelf ook de BD (audio en trigger, ≥ 64 aan) |
| 79 | INGANG: 0–25 AUTO, 26–51 PULS, 52–77 PULS 24, 78–103 AUDIO X1, 104+ AUDIO X4 |
| 83 | elke waarde: alle sporen naar stap 1 (niet in presets) |
| 84 | MIDI UIT: elke stap als noot op **kanaal 10** (≥ 64 aan, standaard aan) |
| realtime | F8 klok · FA start (stap 1) · FB continue · FC stop |

Presets bewaren de patronen en de klokinstellingen mee: het zijn CC's. De kitklanken (CC op kanaal 10) zitten nog niet in presets.

**Drumcomputer op MIDI-kanaal 10 (General MIDI).** Elke stap van elk spoor speelt zijn 909-klank op de pedal en gaat als noot naar buiten over USB en BLE, zodat de sequencer ook een externe drumcomputer aanstuurt. Noten die op kanaal 10 binnenkomen spelen de kit.
- Noten: BD 36, SD 38, LT 41, MT 45, HT 48, CP 39, CH 42, OH 46.
- Velocity 100, en 127 op een accent. De note-off volgt ~8 ms later.
- De noten gaan via de native MIDI-schrijver per poort (`0x4001851a`), onder dezelfde mutex als de native SysEx-verzender, vanuit de taak `enc_poll` (elke ~8 ms). Reken dus op tot ~8 ms jitter, plus wat BLE zelf toevoegt.
- **MIDI in op kanaal 10:** noot 36 (of 35) speelt de BD; de andere drumnoten komen met de 909-kit. Op de andere kanalen speelt elke noot de BD, zoals voorheen.

**Op de pedal**
- Het thuisscherm is de sequencer: per spoor een stappenstrook (één cel = één zestiende voor elk spoor, zodat verschillende lengtes in de tijd gelijk lopen), plus de cirkel van het gekozen spoor met de slagen als veelhoek.
- A en B zijn sinds beta16 omgedraaid: A is encoder 2, B encoder 1 (`NC_UI_A_IS_ENC1` in `screen.c`).
- **A en B draaien allebei een waarde. Kort drukken zet die knop op de volgende parameter. B lang = een niveau dieper, A lang = een niveau terug; terug kom je altijd uit op de sequencer.**
- Sequencer: A draaien = HITS, B draaien = LENGTE (B kort: ROTATIE, ACCENT), A kort = volgend spoor, B lang = KLANK.
- KLANK: A of B draaien = blok (909, SHERMAN, MACKIE, SEQ), B lang = openen, A lang = sequencer.
- In een blok: A en B staan elk op een eigen parameter (A begint op de eerste, B op de tweede) en lopen met kort drukken over alle pagina's van het blok. Het scherm toont de pagina van de knop die je het laatst gebruikte; onderaan staan beide. A lang = terug naar KLANK.
- DRUMS (blok 5) heeft een pagina per klank: SD, LT, MT, HT, CP, RS, HH, CYM en CB, met TUNE, TONE/DECAY/SNAPPY/DENSITY en LEVEL. Ze gaan als CC op MIDI-kanaal 10 naar de keten en zitten nog niet in presets.
- MACKIE heeft alleen GAIN, HI, MID, MID FREQ, LOW en VOLUME. TRIG SENS staat in het 909-blok (pagina TRIG).
- Kit-routing: de BD en de ingang gaan door de Sherman, de rest van de kit gaat direct naar de Mackie.
- Het blok SEQ bevat KLOK INGANG, INGANG, KLOK MIDI, INGANG>BD en MIDI UIT CH10.
- Rechtsboven staat wat AUTO vond en het tempo, bv. `IN TRIG 120 MIDI`.
- Getest in `test/seq.c` en `emulate.py`.

## Verificatie
- 909: de rustpitch volgt uit de componenten alleen en komt uit op **~56 Hz**. De sweep start bij ~215 Hz (accent max), het TUNE-bereik is τ 7–29 ms en DECAY loopt tot ~0,9 s (tot −40 dB).
- Trigger: 24/24 pulsen gedetecteerd. Op de drumloop vuurden alle kicks, snares en toms, plus een deel van de ghost-hats (hangt af van de gevoeligheid).
- Sherman-modelaliasing (gemeten op 44,1 kHz; op 48 kHz ligt de aliasing lager. 44,1 kHz tegen een 8× oversampled referentie op identieke ingang, met 16× als controle): alles wat alleen in het model zit ligt **≥ 41 dB** onder het maximum (de rest boven 15 kHz bij maximale bleed). Zonder bleed is dat ≥ 52 dB.
- Mackie-EQ: de simulatie in C komt op ±0,4 dB tot 12 kHz overeen met een onafhankelijke frequentiedomein-analyse van hetzelfde netwerk (`test/mna.py`). Die analyse geeft: vlak ≈ 0 dB, HI ±15 dB vanaf 8 kHz (+18 dB @ 12 kHz), MID ±13 dB @ 2,5 kHz, LO ±14 dB @ 80 Hz, LO CUT −4 dB @ 80 Hz, −16,5 dB @ 50 Hz. Totale Mackie-respons vlak: ±0,7 dB tot 18 kHz. De MID is sinds 2026-11-29 instelbaar zoals op de grotere VLZ PRO-tafels (MID FREQ, CC 9): het R391-netwerk staat dan in het midden en de mid is een piekfilter dat per knopstand op de eigen MID-respons van het circuit is gefit (`CAL`, ≤ 0,4 dB van 800 Hz tot 8 kHz). Op 2,5 kHz is het de mid van de 1202; MID FREQ schuift dezelfde vorm van ~100 Hz tot 8 kHz.
- RISC-V (clang, rv32imafdc/ilp32d, -O2, geëmuleerd met Unicorn): de uitvoer komt overeen met de host-build.

Firmware 1.2 draait op **48 kHz**, in blokken van 64 frames (1,33 ms per callback; bron: re-nanocore `firmware-1.2-audio.json`). `make rv` meet daarom op 48 kHz:

| | instructies/sample (gem. / zwaarste blok) | MIPS @ 48 kHz (gem. / zwaarste blok) |
|---|---|---|
| standaard | ~2 660 / ~3 170 | ~128 / ~152 |
| sync 1.5, lage klokken + bleed | ~2 130 / ~2 540 | ~102 / ~122 |
| worst case (beide cutoffs maximaal) | ~5 850 / ~6 360 | ~281 / ~305 |

De Mackie op 2× kost nu ~1 550 instructies/sample (EQ-circuit ~710, clippers ~510, halfband ~330). Code: 21 KB, state: 5,6 KB.

## Op de pedal: firmware 1.2 (experimenteel)

**Installeren:** https://plieuw.github.io/nanohardcore/install/ (desktop Chrome/Edge, ook op een Chromebook). Eerst een backup maken kan via https://plieuw.github.io/nanohardcore/backup/ (alleen lezen).

De keten zit als **HARDCORE** in het FX2/PITCH-slot (de plek van de Octaver). De rest van de firmware blijft origineel: BLE-MIDI, USB-MIDI, presets en de updater.

**Fase B (in `build.py`, nog niet op de installatiepagina):** na 3 s neemt HARDCORE ook het scherm en de twee draaiknoppen over: het vector-opstartscherm, daarna de eigen UI. Zie [`docs/eigen-firmware.md`](docs/eigen-firmware.md).

**Fase A (in `build.py`, nog niet op de installatiepagina):** na 3 s audio vervangt HARDCORE de héle native effectketen en de versterker/NAM. Ingang → 909 → Sherman → Mackie → uitgang, wat het preset ook is. MIDI-CC's en noten gaan dan altijd naar HARDCORE. Tijdens die eerste 3 s, en na een CPU-fout, draait de stock-keten. Haken, adressen en de emulatie: [`docs/eigen-firmware.md`](docs/eigen-firmware.md).

**Hoe:** de route van [re-nanocore](https://github.com/jcuhnoio/re-nanocore) (MIT) voor hun op hardware geteste 1.2-Octaver.
- Er komt een reset-shim bij die de payload achter de native BSS kopieert.
- Vier haken in het PITCH-slot: dispatch, init, reset en shift.
- De ring wordt vergroot van 8 naar 64 KB.
- Zeven UI-haken voor de naam, de 11 knoppen, de waardeweergave en de defaults.
- De heap verschuift en de FIT-hashes worden bijgewerkt.

Onze native wijzigingen zijn een **strikte deelverzameling** van die van de geteste Octaver-image: alles wat wij veranderen, veranderen zij ook. Wij laten UniVibe en de diagnosehaak weg. De stock-hash van de gebackupte pedal is gelijk aan die van hun geteste 1.2.

| controle | resultaat |
|---|---|
| payload | 28 KB code; 3,8 KB state in de 64 KB-ring |
| reset-shim in Unicorn (re-nanocore `check_octave_120_boot`) | payload exact gekopieerd, native entry bereikt, registers behouden, BSS-clear raakt payload niet |
| functionele emulatie van de gepatchte image (`firmware/nanocore-1.2/emulate.py`) | init 85k instructies (~0,24 ms); 3 s stil in de triggerstand, daarna verwerkt; bewaking latcht bypass (triggerstand: stil) en toont CPU LIMIT |
| CPU (RV32, 360 instr/µs zoals gemeten op de pedal) | standaardknoppen gem. 36%, zwaarste blok 43%; zwaarste knopstand 52,5% (grens 65%) |
| browserinstaller tegen de backup + nagebootste Lupgrader | 8 sectoren geschreven, exact gelijk aan de build; terugzetten geeft exact stock; 1.10 en een beschadigde image geweigerd |

**MIDI via Bluetooth (BLE) en USB:** zolang HARDCORE het FX2-effect is, gaan CC's en noten naar de keten. Alle kanalen werken, en de volledige CC-tabel hierboven geldt. Een noot laat de 909 slaan. Programmawissels, SysEx, klok en de updater-SysEx gaan ongewijzigd naar de originele firmware; als HARDCORE niet actief is, gaat alles daarheen. De haak zit op de native berichtfunctie `0x4002db26`, die beide poorten bedient. Berichten gaan via een wachtrij en worden verwerkt tussen twee audioblokken. Volledige beschrijving: [docs/ble-midi.md](docs/ble-midi.md). Dit is de enige haak buiten de geteste Octaver-set. Met een EQ-CC in elk blok in de zwaarste stand blijft de CPU op max 61%.

**Pedalknoppen:** SENS · TUNE · DECAY · DRIVE · FREQ · RESO · L-B-H · ENV>F (midden = 0) · HARM (FREE/x2/x4/x16) · INPUT (909 / 909+DRY / AUDIO / AUD+909) · LEVEL. Het Sherman-filterplafond op de pedal is 8 kHz (`CHAIN_DEV_FMAX`), zodat de zwaarste stand binnen het budget blijft.

**Bouwen** (lokaal; de backup komt niet in de repo):
`python3 firmware/nanocore-1.2/build.py --backup nanocore-1.2-stock-backup.bin --re-nanocore PAD --manifest docs/install/hardcore-1.2.json`
en daarna `python3 firmware/nanocore-1.2/emulate.py PAD`.

Het manifest bevat onze code plus 78 bytes aan originele instructies op de haakplekken (als controle) en bijgewerkte hashes; geen vendorimage.

**Eerste hardwaretest**
1. Bewaar `nanocore-1.2-stock-backup.bin`.
2. Installeer, zonder audio aangesloten.
3. Controleer na de herstart dat de pedal normaal opstart en dat USB- en BLE-MIDI werken.
4. Maak een preset met alleen HARDCORE aan, op laag volume. Na 3 s droog komt de keten in.
5. Probeer de knoppen en noteer het als er CPU LIMIT verschijnt.
6. Test "Origineel terugzetten".

**Restrisico:** start een image niet op, dan is de enige bekende herstelroute de updater. Die opent via de draaiende app; of de bootloader zelf DFU aanbiedt, is niet bekend. Dat risico wordt kleiner doordat het opstartpad gelijk is aan het geteste pakket en in emulatie is gecontroleerd.

## Integratie op de NanoCore: wat nog moet
- Het bewezen patch-slot (Velvet Vibrato) is 1 392 bytes. Deze keten is ~16 KB code, dus die past daar niet in. Nodig is een grotere code-plek: het FIT-segment uitbreiden (de OS-partitie heeft ~124 KB rekenkundige ruimte, maar die is nog niet als uitvoerbaar gemapt bevestigd) of een gedoneerde effectroutine.
- De 5,6 KB state moet uit een eigen allocatie komen, met init/reset-paden.
- De MIDI-CC's moeten gekoppeld worden aan de NanoCore-parameterbank (12 float-slots per node), of via de SysEx-route van de editor.
- Het CPU-budget op de echte hardware is onbekend (de kloksnelheid is niet vastgesteld). Als het krap wordt, verlaagt `fmax` in `sherman.c` het worst case (minder klokflanken per sample).

## Bestanden
- `dsp/` — freestanding C99 (geen libm, geen malloc): `bd909.c`, `sherman.c`, `mackie.c`, `mkcirc.c` (circuitsimulator), `chain.c`, `mathx.h`
- `host/render.c` — offline renders · `test/alias.c` + `alias_an.py` — aliasingtest · `test/mna.py`, `eqresp.c`, `flat.c` — Mackie-verificatie · `test/fit909.c` — 909-kalibratie · `rv/` — RISC-V build + emulator/profiler
- `docs/` — GitHub Pages-site met de demo's (mp3) en spectrogrammen; `out/` wordt door `make render` gevuld

## Licentie en bronnen
GPL-3.0. Niet gelieerd aan Livtra, Roland, Sherman of Mackie. Gebruikte documentatie: TR-909 Service Notes (1984), Mackie 1202-VLZ PRO-schema (990-217-00 rev B), Sherman Filterbank-handleiding, LTC1060-datasheet, en [re-nanocore](https://github.com/jcuhnoio/re-nanocore) voor de NanoCore-ISA en -ABI. Die documenten staan om auteursrechtelijke redenen niet in deze repo.
