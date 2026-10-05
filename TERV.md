# GuitarSlayer – terv

Keverő plugin (VST3, 64 bit) elektroakusztikus gitárhoz, FL Studióhoz.
Cél: a DI-n (piezo hangszedőn) felvett gitárból szép, „stúdiós” hangzás, kevés gombbal.
Mikrofonos felvétellel is működik. Utólagos keverésre készül, de valós időben is használható.

## Felszerelés, amire hangolva van

- Gitár: Cort klasszikus elektroakusztikus, **nejlonhúros**, nyereg alatti piezo
- Hangkártya: Focusrite Scarlett Solo 3rd Gen (1: XLR mik, 2: INST jack)
- DAW: FL Studio, 48 kHz, ASIO, 64–128 minta puffer

## Alapelv

A piezo a nyeregcsont nyomását méri, nem a gitár hangját, ezért:
- hiányzik a test rezonanciája (≈100 Hz és 180–220 Hz) → vékony,
- túl sok a felső közép (nejlonnál ≈ 1–3,5 kHz) → „műanyagos” / „quack”,
- rideg a teteje.

Megoldás (Fishman Aura, LR Baggs Voiceprint elve): **piezo → mikrofon átalakítás**
(testmodell / IR), utána klasszikus keverési lánc.

## Jelút

Monó bemenet, sztereó kimenet.

| # | Modul | Alapérték (nejlon, DI) | Mik módban |
|---|---|---|---|
| 1 | Bemeneti szint (Learn) | cél ≈ −18 dBFS RMS | ugyanaz |
| 2 | Mélyvágás | 85 Hz, 18 dB/okt | 75 Hz, 12 dB/okt |
| 3 | Piezo-javító | dinamikus vágás 2 kHz (1–3,5 kHz), Q 2, max −5 dB; ridegség-shelf 6 kHz −1,5 dB; tranziens-lágyítás | ki |
| 4 | Testmodell | rezonancia ≈100 Hz és ≈200 Hz, keskeny notch-ok (test/szoba reflexió); később IR | ki |
| 5 | Sárosság (dinamikus) | 250 Hz (200–300), kevés | erősebb (közelhatás) |
| 6 | Dobozosság | 430 Hz, Q 1,5, −2 dB | 400 Hz, −2 dB |
| 7 | Kompresszor | 2:1, attack 20 ms, release 80 ms, 1–3 dB | ugyanaz |
| 8 | Tónus EQ | Melegség: low shelf 150 Hz; Jelenlét: bell 3,5 kHz; Levegő: high shelf 8 kHz | Levegő 10–12 kHz |
| 9 | Élesség (dinamikus) | 3–5 kHz, csak ha kell | ugyanaz |
| 10 | Szaturáció | enyhe, szalagos, min-fázisú túlmintavételezés | ugyanaz |
| 11 | Sztereó kép | enyhe szélesítés, mono-kompatibilis | ugyanaz |
| 12 | Reverb (plate, FDN) | pre-delay 10–25 ms, decay 0,7–2 s, reverb-HPF 300–600 Hz, LPF 8 kHz | ugyanaz |
| 13 | Limiter | plafon −1 dBTP | ugyanaz |

A problémás sávok (2–6) a kompresszor **előtt** vannak, a szépítő EQ (8) **után**.

### Kompresszor a Stílus kapcsolótól függően

| | Ujj | Pengető |
|---|---|---|
| Ratio | 2:1 | 3:1 |
| Attack | 15–30 ms | 10–15 ms |
| Release | 60–100 ms | 80–150 ms |
| Csökkentés | 1–3 dB | 3–5 dB |

## Frekvenciatérkép

| Sáv | Tartalom |
|---|---|
| < 80–90 Hz | dübörgés, kezezaj |
| ≈ 100 Hz | test légrezonancia (Helmholtz) |
| 180–220 Hz | fedlap-rezonancia, „test” |
| 200–300 Hz | sárosság |
| 300–500 Hz | dobozosság |
| 0,8–1,6 kHz | orrhang |
| 1–3,5 kHz | piezo „műanyag” / quack (nejlon) |
| 1,5–4 kHz | húrcsúszás (tekercselt basszushúrok) |
| 3–5 kHz | jelenlét, hangindítás |
| 6–8 kHz | ridegség |
| 7,5–8 kHz felett | levegő (nejlonnál) |

## Makrók (Egyszerű nézet)

| Gomb | Mit mozgat |
|---|---|
| Test | testmodell/IR aránya, 100 és 200 Hz rezonancia |
| Melegség | low shelf, szaturáció, Levegő kicsit le |
| Csillogás | Jelenlét, Levegő, vele nő az Élesség-védelem |
| Ütősség | kompresszor attack és ratio |
| Tér | reverb mix, decay, szélesség |
| Tisztítás | piezo-javító, Sárosság, Dobozosság mértéke |

Kapcsolók: **Forrás** (DI / Mik / DI+Mik), **Stílus** (Ujj / Pengető), **Élő**, **Bypass**, **A/B**, **Learn**.
Haladó nézet: a teljes lánc, modulonként kapcsolható.

## Presetek

Natural Nylon · Intim · Bossa / Latin · Ballada · Pop pengetővel · Zenekarban

## Valós idő

- Élő módban nulla saját késleltetés: IIR szűrők, lookahead nélküli kompresszor,
  nulla késleltetésű particionált konvolúció, min-fázisú túlmintavételezés.
- Direct Monitor KI a Focusrite-on, hogy a plugin hallatszódjon.

## Kényelmi funkciók

- Szintkiegyenlített bypass (hangosabb ≠ jobb).
- Mérők: bemenet, kimenet, kompresszor-munka.

## Fejlesztési lépések

1. Alapmotor: Forrás-mód, 1–8 + 13 modul (parametrikus testmodell), makrók, bypass, Élő mód, mérők
2. Reverb, szaturáció, dinamikus EQ-k, sztereó kép
3. Presetek, Stílus kapcsoló, A/B
4. Learn (szint + spektrum célgörbéhez)
5. Saját IR készítő (DI + telefon/mikrofon, automatikus időigazítás), DI+Mik mód
6. Húrcsúszás-szelídítő
7. Igényes felület

## Állapot

- **1. lépés kész (v0.1):** Source (DI / Mic), Style (Fingers / Pick), mélyvágás, dinamikus
  piezo-javító, ridegség-shelf, parametrikus testmodell, dinamikus Sárosság, Dobozosság,
  kompresszor, tónus EQ, dinamikus Élesség, limiter, 5 makró (Body, Warmth, Sparkle, Punch,
  Clean), Input/Output, szintkiegyenlített Bypass, mérők (IN / GR / OUT).
  Késleltetés: 0 minta.
- **2–5. lépés kész (v0.2):**
  - SPACE (FDN reverb: Room / Plate / Hall, szűrt zengés), ECHO (tempóra szinkronizált,
    szűrt ping-pong, 1/4, 1/8, 1/8 pontozott), szaturáció (ADAA, késleltetés nélkül),
    tranziens-formálás a PUNCH-on.
  - Takarítás: HUM (50/60 Hz + 5 felharmonikus), NOISE (expander), TAME (a Learn által
    talált legfeljebb 3 rezonanciát vágja dinamikusan).
  - 8 gyári preset + saját presetek (`Dokumentumok\GuitarSlayer\Presets`), A/B.
    A presetek nem írják felül a Learn eredményét, a bemeneti szintet és a forrást.
  - Learn: 10 s játék → bemeneti szint (−18 dBFS RMS), 4 sávos hangszín-illesztés,
    rezonanciák, DI+Mic módban időigazítás és polaritás.
  - Body IR: IR készítés DI + mikrofon (vagy telefon) felvételből, akár eltérő
    mintavételezéssel és kezdési időponttal, minimum-fázisú IR (`Dokumentumok\GuitarSlayer\IR`),
    IR betöltés. Body gomb = IR aránya.
  - DI + Mic mód (Scarlett: 1. bemenet = mik = bal, 2. bemenet = DI = jobb), Blend, Align, polaritás.
  - Haladó panel: 3 sávos EQ, Learn eredménye (szerkeszthető), IR, DI + Mic.
- Az Élő mód kapcsolóra nincs szükség: a teljes lánc nulla késleltetésű.
- Nincs kész: 6. lépés (húrcsúszás-szelídítő). Ehhez valódi felvétel kell, hogy a csúszás és a
  hangindítás megkülönböztethető legyen.
- A dinamikus EQ-k küszöbei, a Learn célgörbéi és a makrók értékei becsültek,
  valódi felvételen fülre kell hangolni őket.

Fordítás: `cmake --build build --config Release --target GuitarSlayer_VST3`
Offline teszt: `build\GuitarSlayerTest_artefacts\Release\GuitarSlayerTest.exe`
(módok, bypass, reverb lecsengés, Learn pontosság, IR készítő ismert szűrővel, CPU)
Felület képe: `build\GuitarSlayerSnapshot_artefacts\Release\GuitarSlayerSnapshot.exe <mappa>`

## Technika

Név: **GuitarSlayer**. Felület nyelve: **angol** (Body, Warmth, Sparkle, Punch, Space, Clean).

C++17, JUCE (CMake FetchContent), Visual Studio 2022 Build Tools.
Telepítés: `C:\Program Files\Common Files\VST3`, majd FL Studio → Plugin Manager → Find plugins.
