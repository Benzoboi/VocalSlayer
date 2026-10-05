# VocalSlayer AI – Pro terv

Cél: egy plugin, amivel a vokál keveréshez semmi más nem kell. Laikus is tudja használni
(Simple mód, AI beállít mindent), profi is (Pro mód, minden paraméter elérhető).

Megjegyzés: a konkurens termékek *funkcióit és koncepcióit* vesszük alapul, a kódjukat, a
nevüket és a kinézetüket nem másoljuk (az jogilag sem mehet).

---

## 1. Piaci áttekintés (vokálhoz használt pluginok)

### Soundtoys
| Plugin | Mire való | Kulcsfunkciók |
|---|---|---|
| EchoBoy | Delay (a vokál-delay etalonja) | 30 stílus (tape, analog, digital, lo-fi), Single/Dual/Ping-Pong/Rhythm mód, groove/feel (swing), saturáció a visszacsatolásban, wobble (tape ingadozás), diffúzió, szűrők |
| Decapitator | Analóg szaturáció | 5 karakter (A, E, N, T, P), Drive, Tone, Low/High Cut, „Punish”, Thump, Mix |
| Little AlterBoy | Pitch/formáns | Pitch, Formant, Robot, Drive, Mix, MIDI-vezérlés |
| MicroShift | Szélesítés | 3 stílus: apró pitch-eltolás + késleltetés L/R, Focus (mélyek mono) |
| Little Plate / SuperPlate | Plate reverb | Decay, Low Cut, Mod, 5 plate-típus |
| Crystallizer | Granulált visszhang | Fordított, pitch-elt szemcsék, kreatív vokálhoz |
| Devil-Loc | Brutális kompresszió | „Crush” színező kompresszió |
| Tremolator / PanMan / FilterFreak / PhaseMistress | Modulációk | Ritmikus hangerő, pan, szűrő, fázis |

### Waves
| Plugin | Mire való | Kulcsfunkciók |
|---|---|---|
| CLA-76 / CLA-2A | FET / opto kompresszor | Karakteres, gyors / lassú kompresszió |
| CLA Vocals, Scheps Omni Channel | „Minden egyben” csatorna | Előre összerakott lánc, egyszerű kezelés |
| Vocal Rider | Automatikus hangerő-követés | Target, Range, Sensitivity, zene-sidechain, automatizáció írása |
| Renaissance Vox / DeEsser, Sibilance | Kompresszió, de-esser | Sibilance: transzparens, frekvenciasáv nélküli detektálás |
| F6 | Dinamikus EQ | 6 sáv, mindegyik lehet dinamikus, sidechain |
| Waves Tune Real-Time | Hangmagasság-javítás | Speed, Note Transition, Ignore Vibrato, Formant korrekció, skála/billentyűzet |
| Clarity Vx / NS1 / X-Noise / X-Click / DeBreath | Javítás | AI zajszűrő (egy csúszka), kattogás, légzés |
| H-Delay / H-Reverb / RVerb | Delay, reverb | Szűrők, moduláció, LoFi, részletes zengés-paraméterek |
| Abbey Road Plates / J37 / Kramer Tape | Karakter | Plate reverb, szalag-szaturáció, wow/flutter |
| Doubler / S1 Imager / MV2 | Szélesség, dinamika | Duplázás, sztereó kép, felfelé kompresszió |
| Aphex Vintage Exciter / Vitamin | Fény | Felharmonikus-gerjesztés, multiband fényesítés |
| Curves AQ, Sync Vx | AI | Automatikus EQ, vokál-szinkron |
| WLM | Loudness | LUFS, true peak |

### FabFilter
| Plugin | Mire való | Kulcsfunkciók |
|---|---|---|
| Pro-Q 4 | EQ (iparági standard) | Akár 24 sáv, sávtípusok (bell, shelf, cut 6-96 dB/okt, notch, tilt, band-pass), dinamikus EQ sávonként, spektrális dinamika, élő spektrum-analizátor, kattintható grafikon, EQ Match, ütközés-kijelzés sidechainnel, M/S, fázismódok, sáv-szóló |
| Pro-C 2 | Kompresszor | 8 stílus (Clean, Classic, Opto, Vocal, Mastering, Bus, Punch, Pumping), threshold, ratio, knee, attack, release, range, lookahead, hold, mix (párhuzamos), sidechain EQ, GR-grafikon |
| Pro-DS | De-esser | Single Vocal / Allround mód, Split vagy Wide band, frekvenciatartomány, threshold, range, lookahead, **Listen** (csak a kivágott rész hallgatása) |
| Pro-G | Gate/expander | Threshold, ratio, range, attack, hold, release, lookahead, sidechain szűrő |
| Pro-MB | Multiband dinamika | Sávonként kompresszió / expanzió, dinamikus fázis |
| Pro-R 2 | Reverb | Space, Decay Rate, Character, Distance, Brightness, Stereo Width, **Decay Rate EQ** (frekvenciánkénti lecsengés), Post EQ, moduláció |
| Saturn 2 | Multiband szaturáció | 28 stílus (tape, tube, amp, transformer…), sávonként drive/feedback/dynamics, modulátorok |
| Timeless 3 | Delay | Szűrők, moduláció, pitch, tape, freeze, szabad routolás |
| Pro-L 2 | Limiter | True peak, LUFS célszint, stílusok |

### Valhalla DSP
| Plugin | Mire való | Kulcsfunkciók |
|---|---|---|
| VintageVerb | Reverb (vokál-kedvenc) | 19 algoritmus (Concert Hall, Bright Hall, Plate, Room, Chamber, Random Space, Chorus Space, Ambience, Sanctuary, Dirty/Smooth Plate, Nonlin…), 3 színmód (1970s / 1980s / Now), PreDelay, Decay, Size, Attack, Early/Late Diffusion, Mod Rate/Depth, High/Low Cut, Bass Mult + Crossover, High Shelf |
| Room / Plate | Reverb | Early/late szakasz külön, lecsengés-szorzók |
| Shimmer / SuperMassive | Óriás terek | Pitch-shiftelt visszacsatolás (shimmer), végtelen lecsengés, freeze |
| Delay | Delay | Tape / BBD / Digital / Ghost / Pitch mód, Age, Drive, Diffusion, Pitch, Ducking |
| Space Modulator / FreqEcho / UberMod | Modulációk | Flanger/doubler, frekvenciaeltolásos visszhang |

### FL Studio saját pluginok (referenciaként)
- **Fruity Delay 3:** időzítés (szinkron vagy ms), stereo offset, feedback-mód (normál / ping-pong / invertált), feedback-szűrő cutoff és rezonancia, diffúzió, moduláció, tape-szerű szaturáció, „Time Stretch”, Dry/Wet.
- **Fruity Reeverb 2:** pre-delay, size, diffusion, decay, high damping, low/high cut, early reflection és tail szint, stereo szélesség, moduláció.
- **Parametric EQ 2:** 7 sáv, sávtípusok, spektrum.

---

## 2. Összevetés a VocalSlayer AI-jal

✅ megvan · ◐ részben (csak makró, kevés beállítás) · ❌ hiányzik

| Terület | Állapot | Mi hiányzik |
|---|---|---|
| Hangmagasság-javítás | ◐ | Retune speed ms-ben, Humanize (a hosszú hangok vibratója megmarad), Flex (csak a hanghoz közel javít), vibrato-mélység, hangonkénti tiltás (billentyűzet), MIDI-vezérelt cél, **élő pitch-grafikon** |
| Pitch / formáns / robot / harmónia | ✅ | Mix, MIDI harmónia (opcionális) |
| EQ | ◐ (3 fix sáv + 4 match) | **Teljes parametrikus EQ:** 8 sáv, sávtípusok, meredekségek, sávonkénti dinamika, **élő spektrum + kattintható grafikon**, sáv-szóló, **EQ-illesztés referencia számhoz** |
| Kompresszor | ◐ (FET + opto, 1 makró) | Stílus (VCA / FET / Opto / Vari-Mu), minden paraméter (threshold, ratio, knee, attack, release, makeup), **párhuzamos mix**, sidechain HPF, GR-grafikon |
| Multiband dinamika | ❌ | 3-4 sávos kompresszor / expander (pl. csak a „kiabálós” felső közép) |
| De-esser | ◐ | Frekvenciatartomány, Split/Wide, threshold, range, **Listen (delta)** |
| Gate / expander | ◐ | Minden paraméter: threshold, range, attack, hold, release, lookahead |
| Zajszűrés | ◐ | Részletes: mérték (dB), érzékenység, sávok, **„tanuld meg a zajt” gomb**, delta listen |
| Szaturáció | ◐ (6 mód, 1 gomb) | Drive, Tone, Low/High Cut, Mix, Output, **multiband mód**, több karakter (Transformer, Console, Exciter), kimenet-kompenzáció ki/be |
| Exciter | ❌ | Felharmonikus fényesítés (az AIR EQ alternatívája) |
| Delay | ◐ (slap + ping-pong) | **FL Delay 3 / EchoBoy szint:** L/R külön idő, ms vagy szinkron, triola és pontozott, swing, feedback, módok (mono / stereo / ping-pong / fordított), HP/LP a visszacsatolásban, szaturáció, wow/flutter (tape), diffúzió, moduláció, pitch a visszacsatolásban (shimmer), freeze, ducking mérték, szélesség |
| Reverb | ◐ (3 típus, 1 gomb) | **VintageVerb / Pro-R szint:** algoritmusok (Plate, Room, Hall, Chamber, Ambience, Shimmer, Gated), pre-delay (ms / szinkron), decay, size, early/late arány, diffúzió, damping, bass-szorzó, moduláció, pre/post EQ, szélesség, freeze, ducking |
| Szélesítés | ◐ (doubler) | MicroShift-stílus (pitch + delay), Haas, width, mono-kompatibilitás-jelző |
| Modulációk | ✅ | Rate (szinkron), depth, feedback, mix |
| Stutter / filter / reverse | ✅ | Rate és rezonancia beállítás, tremolo, auto-pan |
| Limiter / loudness | ◐ | Ceiling, true peak, **LUFS célszint (auto gain)** |
| Mérők, vizualizáció | ◐ | Spektrum, GR-előzmény, pitch-grafikon, korreláció |
| Munkafolyamat | ◐ | **Simple / Pro mód**, modulonkénti bypass, delta-hallgatás, undo/redo, átméretezhető ablak, preset-kategóriák és kedvencek, preset-zárolás (pl. EQ marad presetváltáskor), A→B másolás |
| AI | ◐ (Analyze) | **Asszisztens:** műfaj + intenzitás alapján teljes lánc, **referencia-illesztés** (WAV-ból hangszín-cél), modulonkénti „AUTO” gomb, folyamatos auto gain staging |

---

## 3. A Simple / Pro rendszer terve

**Alapelv: egy hang, két nézet.**

- **Simple mód:** a mostani nagy gombok és presetek. Minden gomb egy „makró”, ami a háttérben
  sok pro paramétert állít egyszerre.
- **Pro mód:** minden modul saját panelt kap, minden paraméterével. Amit itt állítasz, az a
  valódi beállítás. A makró csak kiindulópontot ad.
- **Kapcsolat:** a makró elforgatása átírja a hozzá tartozó pro paramétereket (ez látszik is a
  Pro nézetben). Ha a Pro nézetben valamit kézzel állítasz, a makró mellett egy „CUSTOM” jelzés
  jelenik meg, és a makró már csak finoman tolja el az értékeket, nem írja felül a munkádat.
- **AI:** az ANALYZE és az új Asszisztens a pro paramétereket állítja be. Minden modulban van
  egy **AUTO** gomb: csak azt az egy modult állítja be újra az elemzés alapján.
- **Presetek:** a teljes pro állapotot mentik, a zárolt modulok kivételével.

### Pro panelek modulonként

| Modul | Pro paraméterek |
|---|---|
| **Tune** | Key, Scale, Retune (ms), Humanize, Flex, Vibrato, hang-tiltó billentyűzet, formáns-megtartás, Mix, élő pitch-grafikon |
| **Pitch FX** | Pitch, Formant, Robot, Harmony (típus, szint, pan, detune, késleltetés), Mix |
| **Cleanup** | Denoise (mérték dB, érzékenység, Learn Noise, delta), De-Room (mérték, lecsengés), Smooth (mélység, érzékenység, tartomány, sebesség, delta), Breath (csökkentés dB, érzékenység), De-Click, Plosive, Gate (threshold, range, attack, hold, release) |
| **EQ** | 8 sáv (bell, low/high shelf, low/high cut 12-48 dB, notch, tilt), frekvencia, gain, Q, sávonként Dynamic (threshold, range), élő spektrum, kattintható grafikon, sáv-szóló, EQ Match (referencia) |
| **De-Esser** | Frekvencia (tartomány), Split/Wide, threshold, range, attack/release, Listen |
| **Compressor** | 2 fokozat; mindkettő: Style (VCA / FET / Opto / Vari-Mu), threshold, ratio, knee, attack, release, makeup (auto), mix, sidechain HPF; GR-grafikon |
| **Multiband** | 3 sáv (keresztezés állítható), sávonként threshold / ratio / range, felfelé és lefelé |
| **Grit Pro (torzítás)** | Kb. 14 karakter: Tape, Tube, Transformer, Console, Overdrive, Distortion, Amp, Fuzz, Rectify, Wavefold, Bitcrush, Downsample, Phone, Megaphone/Radio. Drive, Mix, Output (auto-kompenzáció ki/be), Pre/Post Low/High Cut, Tone, Tilt, Bias/Asymmetry, Dynamics (hangerőfüggő torzítás), Punish, Stereo spread, két fokozat sorban, Multiband mód (3 sáv, sávonként drive és karakter), túlmintavételezés ki/be |
| **Exciter** | Felharmonikus fényesítés, frekvencia, mennyiség, mix |
| **Fan** („ventilátorba éneklés”) | Speed (Hz vagy szinkron), Depth, Blades/Shape (lágy ↔ szaggató), Wobble (pitch- és fázisingadozás), Spin up/down, Stereo, Mix |
| **Delay** | Mód (Mono / Stereo / Ping-Pong / Reverse), L és R idő (szinkron + triola / pontozott, vagy ms), Swing, Feedback, HP/LP + rezonancia, Drive, Wow/Flutter, Diffusion, Mod, Pitch (shimmer), Freeze, Duck, Width, Mix |
| **Reverb** | Algoritmus (Plate, Room, Hall, Chamber, Ambience, Shimmer, Gated, Reverse), Pre-delay (ms / szinkron), Decay, Size, Early/Late, Diffusion, Damping, Bass Mult, Mod, Low/High Cut, Width, Freeze, Duck, Mix |
| **Width** | Doubler, MicroShift-stílus, Haas, Width, mono-jelző |
| **Output** | Limiter (ceiling, true peak), LUFS-cél, auto gain, kimenet |

### Kiegészítő funkciók
- Modulonkénti bypass (egy kattintás) és **delta listen** (hallod, mit vesz el a modul).
- Undo / redo.
- Átméretezhető ablak (75-200%).
- Preset-böngésző: kategóriák, kedvencek, keresés, zárolás.
- A/B, A→B másolás.

---

## 4. Megvalósítás fázisokban

1. **Pro alap:** Simple/Pro kapcsoló, a motor átállítása pro paraméterekre, a makrók leképezése
   rájuk, CUSTOM jelzés, modul-bypass, átméretezés, undo/redo.
2. **Pro EQ:** 8 sávos parametrikus + dinamikus EQ, élő spektrum, kattintható grafikon.
3. **Pro dinamika:** kompresszor-stílusok és minden paraméter, párhuzamos mix, multiband,
   pro de-esser Listennel, pro gate, limiter + LUFS-cél.
4. **Pro reverb, delay és FAN:** új reverb-algoritmusok (Chamber, Ambience, Shimmer, Gated) és
   minden paraméter; delay FL Delay 3 / EchoBoy szinten; FAN („ventilátorba éneklés”) effekt.
5. **Pro Tune és karakter:** Retune / Humanize / Flex / vibrato, hang-billentyűzet, pitch-grafikon;
   **Grit Pro** (14 karakter, két fokozat, multiband, túlmintavételezés) és exciter; width-modul;
   új torzításos presetek (Crushed Ghost, Industrial, Megaphone, Blown Speaker, Screamo, Lo-Fi Tape).
6. **Pro Cleanup:** részletes zajszűrés (mérték dB, Learn Noise), delta listen mindenhol.
7. **AI Asszisztens:** műfaj + intenzitás → teljes lánc; referencia-illesztés WAV-ból; AUTO gomb
   modulonként.
8. **Preset-böngésző**, gyári presetek átírása a pro paraméterekre, végső hangolás valódi hangon.

Minden fázis végén: offline tesztek, képernyőkép-ellenőrzés, telepítés.
