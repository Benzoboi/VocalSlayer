# VocalSlayer AI 3.0 – teljes feladatlista (KÉSZ)

Minden pont megvalósítva, tesztelve és a felületen elérhető legyen. Állapot: [ ] = hátra van, [x] = kész.

## 1. Harmónia: 4 szólam + háttérvokál stílusok
- [x] 4 független harmónia-szólam (a lead mellett), a pitch-motor 5 szintézis-hangja
- [x] Szólamonként: be/ki, intervallum (unison, 2nd–6th fel/le, oktáv fel/le, diatonikusan a skálában), hangerő, pan, formáns, detune, késleltetés, karakter (Natural / Soft / Airy / Whisper)
- [x] Stílusok: Custom, Octave Down, 3rd Up, 5th Up, 3rd + 5th, Octave Up, 3rd Down, Oct Down + 5th, **Doubles, Octaves, Choir, Whisper**
- [x] „Edit as Custom”: a kiválasztott stílust átmásolja a szólam-beállításokba

## 2. EQ: sáv-szóló és Follow mód
- [x] Band Solo: csak a kiválasztott sáv környékét hallod (a zavaró frekvencia megkereséséhez)
- [x] Follow mód sávonként: a sáv frekvenciája az énekelt hang N-edik felharmonikusát követi (1–8)

## 3. Tune: referencia-hangolás
- [x] A4 = 430–450 Hz (a hangnem-felismerés, a korrekció, a harmónia és a kijelző is ezt használja)

## 4. Smooth (rezonancia-szelídítő) pro
- [x] Attack (a hangindítások megőrzése)
- [x] Sharpness / szelektivitás (keskeny vagy széles vágások)
- [x] Soft / Hard mód

## 5. Limiter pro
- [x] Drive (rátolás), Ceiling, Release (ms) + Auto release, Lookahead (0,1–5 ms, állandó latenciával)
- [x] Stílusok: Transparent, Punchy, Aggressive, Safe, Modern
- [x] Stereo link (0–100%)
- [x] GR-előzmény grafikon

## 6. Delay: Feel és Rhythm mód
- [x] Feel: a visszhang korábban vagy később jön (−30…+30 ms, „rushing / dragging”)
- [x] Rhythm mód többpontos mintákkal (Gallop, Triplet Bounce, Syncopated, Stutter Taps, Cascade), lépésenként hangerő és pan

## 7. Mérők
- [x] Loudness Range (LRA)
- [x] True peak (max, dBTP)
- [x] Korreláció / mono-kompatibilitás
- [x] GR-előzmény (kompresszorok + limiter)

## 8. AI Asszisztens
- [x] „Effects” csúszka (mennyi delay / reverb / modulációs effekt)
- [x] „Width” csúszka (mennyire széles legyen a vokál)

## 9. Preset-keresés
- [x] Kereshető preset-böngésző: szöveges keresés, kategóriák, kedvencek

## 10. Chorus pro
- [x] Tempó-szinkron (rate), hangok száma (1–6), késleltetés (ms), szélesség, mix, high cut

## 11. Pro beállítások a meglévő funkciókhoz
- [x] Double: hangok száma (2 / 4), szélesség, késés, detune, feszesség
- [x] Stutter: mód (Repeat / Gate / Reverse), mix, variáció
- [x] Filter: típus (Sweep / Low Pass / High Pass / Band Pass), tempóra szinkronizált LFO (mélység, sebesség), auto-wah (a hangerőt követi)
- [x] Reverse swell: hossz (szinkron), lecsengés
- [x] Exciter: karakter (Tube / Tape / Bright), harmonics (drive)
- [x] Robot: hang (hangnem alaphangja vagy fix hang), oktáv
- [x] SIT: fókusz-tartomány, maximális emelés, sebesség
- [x] Tame: mélység, szélesség (Q), a talált rezonanciák kijelzése

## 12. Stereo imager (új modul)
- [x] Stereoize: a monó vokálból sztereót készít, monóban kioltás nélkül (Natural / Wide / Haas mód)
- [x] 3 sávos szélesség (low / mid / high, állítható keresztezési pontokkal)
- [x] Mono bass (a mély monóban marad egy frekvencia alatt)
- [x] Pan / balance
- [x] Korrelációmérő a modulban

## 13. Felület
- [x] Jól elkülönülő Basic és Pro mód saját színvilággal
- [x] Súgósáv alul: a gomb fölé állva magyarázat
- [x] Első indításkor rövid bemutató (átugorható)
- [x] Vezetett lépések Basic módban (1. Analyze → 2. Style → 3. Fine-tune), kipipálással
- [x] Szavas értékek Basic módban (Off / Subtle / Medium / Strong / Max)
- [x] Új Pro modulok és panelek: IMAGER, 4 szólamú harmónia-szerkesztő, limiter és mérők
- [x] Angol nyelvű felület

## 14. Minőségbiztosítás
- [x] Minden új funkcióra mérhető offline teszt
- [x] Minden nézet képernyőképes ellenőrzése
- [x] Presetek frissítése az új paraméterekkel, új presetek (Choir, Whisper, Wide Stereo stb.)
- [x] Telepítés, dokumentáció frissítése
