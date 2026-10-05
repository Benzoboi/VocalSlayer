# VocalSlayer AI 4.0

Egy plugin a teljes vokál-keveréshez (VST3, FL Studio). Laikusoknak ott a **BASIC** mód (nagy gombok, az AI
mindent beállít), profiknak a **PRO** mód (modulokból felépíthető lánc, mint egy DAW mixer-sávja). A kettő ugyanazt a hangot vezérli, és a
két mód saját színvilágot kapott: a BASIC lila-türkiz, a PRO sötét-piros. A felület nyelve angol.

## Gyors használat (BASIC)

Az első indításkor egy rövid, 3 oldalas bemutató jelenik meg (átugorható, a **?** gombbal bármikor újra megnyitható).
A tetején vezetett lépések vannak, amelyek kipipálódnak, ha elkészültek:

1. **ANALYZE YOUR VOICE**: énekelj kb. 15 másodpercet. Az AI beállítja a tisztítást, a hangnemet, az EQ-t,
   a de-essert és a kompressziót a hangodhoz.
2. **PICK A STYLE**: az **AI ASSISTANT**-ban válaszd ki a stílust, majd állítsd be az **INTENSITY**
   (mennyire erős), az **EFFECTS** (mennyi delay / reverb / moduláció) és a **WIDTH** (milyen széles) csúszkát.
   Utána **BUILD MY CHAIN**. Vagy válassz presetet a böngészőből.
3. **FINE-TUNE**: tekergesd a nagy gombokat. Minden gomb szavakkal is mutatja az állását
   (Off / Subtle / Light / Medium / Strong / Max, a makróknál Less / Balanced / More).
   A hangszín-gombok (CLEAN, DE-ESS, COMPRESS, BODY, PRESENCE, AIR) **50%-on pontosan azt adják,
   amit az AI vagy a PRO beállítás**, ettől lehet többet vagy kevesebbet kérni.

Oldalak: **MIX** (hangszín, karakter, tér, WIDE, SHINE), **CLEANUP** (javítás, SIT, GATE, RIDE),
**CREATIVE** (pitch, formáns, harmónia, robot, fan, moduláció, stutter, filter, reverse).

Alul a **súgósáv** mindig elmagyarázza, mit csinál az a vezérlő, amely fölött az egér áll.
**BYPASS**: összehasonlítás azonos hangerőn. **UNDO/REDO**, **A/B**. Felvételkor kapcsold be a
**TRACKING** módot (0 ms késés), keveréskor kapcsold ki.

## PRO mód: a lánc (4.0)

A PRO mód úgy működik, mint egy DAW mixer-sávja. Bal oldalon a **SIGNAL CHAIN**: a hang felülről lefelé halad át
a modulokon (VOICE IN → … → OUT). Jobb oldalon a kiválasztott modul oldala látszik.

- **Hozzáadás:**
  - a **+** gombbal vagy a **+ ADD MODULE** gombbal megnyílik a modul-böngésző (kategóriák: Repair, Pitch,
    EQ & Tone, Dynamics, Character, Movement, Stereo & Mix, Space, Output). A modul oda kerül, ahová egy
    vokál-láncban általában való (a második EQ a kompresszorok után, a Limiter a végére …).
  - két kártya közé állva a jelvonalon megjelenik egy **+**: azzal pontosan oda szúrható be.
- **Mozgatás:** bármelyik kártya bárhová húzható. Nincs fix hely: a Denoise, a Tune, a Reverb vagy a Limiter is.
- **Nevek:** automatikusan jönnek, a lánc sorrendjében számozva (EQ, EQ 2, COMPRESSOR 3 …). Dupla kattintással
  bármelyik átnevezhető (például "PARALLEL SMASH").
- **A kártyán látszik:** kategória-szín és ikon, élő alcím (pl. "FET 4.0:1, AI peak", "Plate 1.6 s, 20%"),
  MIX (ha 100% alatt van), AI-jelzés, zár, gain reduction csík és be/ki kapcsoló.
- **Jobb kattintás:**
  - Rename, Duplicate (másolat ugyanazokkal a beállításokkal), Move up / down, Remove,
  - AI role, be/ki, Listen, Lock, AUTO.
- **A modul fejlécében:** AI szerep, ON, AUTO, LOCK, RESET, LISTEN (csak azt hallod, amit a modul kivesz vagy
  hozzáad), REMOVE, és **MIX** (100% alatt párhuzamos keverés, időben igazítva).
- **VOICE IN / OUT:** a bemeneti szint és a tracking mód, illetve a kimenet, a dry/wet és a LUFS célszint.
- **Üres lánc:** a CHAIN menü "Start empty" pontjával a nulláról építhetsz. Ilyenkor a hang érintetlenül megy át.
- **Sztereó:** a hang monón indul, és az első sztereó modultól (harmóniák, Modulation, Doubler, Imager, Delay,
  Reverb …) sztereó. Onnantól minden modul mindkét oldalon dolgozik, a dinamikák összekötve (linked), így a kép
  nem vándorol. A Tune monó hangot vár: egy előtte álló sztereó effektet monóra összegez.
- **Késleltetés:** csak a láncban lévő modulokból jön (Tune, Denoise, De-Click, Limiter, és a légzés-előretekintés,
  ha a De-Breath a lánc elején áll). Kikapcsolt modul nem változtat rajta.

### A modulok

| Típus | Max. | Tartalom |
|---|---|---|
| CLEAN EQ | 1 | Low cut, és az AI dinamikus vágásai (sárosság, dobozosság, orrhang), Tame a mikrofon-rezonanciákra |
| DE-CLICK | 1 | Szájcsettenések |
| DENOISE | 1 | Spektrális zajszűrés (Adaptive / Learned, LEARN NOISE), De-Room, rezonancia-simítás (Smooth) |
| GATE | 3 | Threshold, range, attack, hold, release |
| DE-PLOSIVE | 2 | P és B pukkanások |
| DE-BREATH | 1 | Légzések halkítása |
| RIDE | 1 | Automatikus fader-ride |
| TUNE | 1 | Hangolás, pitch / formáns, robot, 4 harmónia-szólam (a harmóniák innen sztereóvá teszik a láncot) |
| EQ | 8 | 8 sávos dinamikus EQ, élő spektrum, solo, follow. A tone EQ-n: Body / Presence / Air és tone match |
| COMPRESSOR | 8 | Clean / FET / Opto / Vari-Mu, threshold, ratio, knee, attack, release, makeup, sidechain HPF, AI target |
| MULTIBAND | 3 | 3 sávos kompresszor |
| DE-ESSER | 4 | Frekvencia, Split / Wide, threshold, range, air de-ess |
| SATURATION | 4 | 14 karakter, 2 fokozat, multiband |
| AIR | 4 | Exciter: Tube / Tape / Bright |
| MODULATION | 3 | Chorus / flanger / phaser |
| DOUBLER | 3 | Dupla sávok, micro shift, Haas |
| FAN · STUTTER · REVERSE | 1 | Ventilátor-effekt, ütemre vágás, reverse swell |
| FILTER | 3 | Sweep / LP / HP / BP, LFO, auto-wah |
| IMAGER | 2 | Stereoize, 3 sávos szélesség, mono bass, pan, width |
| SIT | 1 | Rásimul a beatre (sidechain) |
| DELAY · REVERB | 4 | Tempó-delay stílusokkal és ritmusmintákkal; 8 reverb típus, ducking |
| LIMITER | 1 | True-peak limiter, 5 stílus |

Egy láncban legfeljebb 32 modul lehet.

### Az AI szerepei

Az EQ-knak, a kompresszoroknak és a de-essereknek **AI szerepük** van (a fejlécben és jobb kattintással állítható):

- **EQ:**
  - AI Clean-Up: sebészi vágások (rezonanciák, zúgás) a kompresszorok előtt,
  - AI Tone: a stílus hangszíne, a Body / Presence / Air és a tone match, a kompresszorok után,
  - AI Full: mindkettő egy EQ-ban,
  - Manual: a tiéd, az AI nem nyúl hozzá.
- **Kompresszor:**
  - AI Peak: gyors, a csúcsokon,
  - AI Level: lassú, az átlagon,
  - AI Target: a te hangodon pontosan a beállított gain reductiont adja (például párhuzamos "New York"
    kompresszor 35% MIX-szel),
  - Manual.
- **De-esser:** az első AI de-esser kapja a teljes illesztést, a további AI de-esserek finom részt vállalnak.

A zárolt (LOCK) modulokat az AI és a presetek nem változtatják.

**Az AI a láncot is építi:** ha a láncot nem kézzel raktad össze, a felvételed alapján beteszi, ami kell (Denoise,
De-Click, Gate, De-Plosive, De-Breath, Ride), mindet a szokásos helyére. Kipróbálja a mérnöki sorrendeket is: a
de-essert a kompresszorok előtt vagy után, az egyetlen EQ-t a kompresszorok után. Kézzel épített láncon csak a
paramétereket állítja, és a riportban leírja, mi segítene (pl. "Add DENOISE to your chain").

**Presetek és láncok:**

- **Minden gyári preset profi, műfajra szabott láncot hoz.** Például Pop: Clean-Up EQ → Peak és Level kompresszor
  → Tone EQ → De-Esser → Saturation → Air → Delay → Reverb → Limiter. A Hip-Hop presetek ezen felül párhuzamos
  New York kompresszort is kapnak.
- **Megmaradó modulok:** a preset megtartja a hangodhoz tartozó javító modulokat és a zárolt modulokat.
- **CHAIN menü sablonok:**
  - Standard,
  - Producer Chain: a te FL-láncod mintájára, 4 EQ-val, multibanddel, szaturációval, airrel és két reverbbel,
  - Parallel Punch,
  - Clean & Natural,
  - Broadcast,
  - Start empty.
- **Saját láncok:** a "Save this chain..." elmenti a modulokat, a sorrendet és minden beállításukat
  (`Dokumentumok\VocalSlayer\Chains`).
- **BASIC gombok:** ha egy gomb modulja nincs a láncban (például ECHO → Delay), az első tekerésre a helyére kerül.
- **Régi projektek:** a 3.x projektek és presetek a régi fix jelút alapján láncot kapnak, csak azokkal a
  modulokkal, amelyek dolgoztak.

## Mérők (alsó sáv)

IN / OUT, COMP és DE-ESS gain reduction, LIMIT, PHASE (korreláció), valamint LUFS: rövid távú (S),
integrált (I), **LRA**, **true peak (dBTP)** és **CORR**. A **MATCH** a kimenetet a LUFS célszinthez igazítja.

## AI funkciók (3.1)

**ANALYZE VOICE**: énekelj kb. 15 másodpercet. Közben egy élő ellenőrzőlista mutatja:
- mennyi éneklés van már meg,
- jó-e a szint, és nincs-e torzítás (clipping),
- hallott-e már S hangokat és szünetet,
- milyen a hangterjedelem.

Utána az AI a háttérben (kb. 3–5 s alatt) ezt csinálja:
1. **Mélyelemzés:** keretenként szétválogatja a felvételt (zöngés hang, S, légzés, plozíva, csend). Ebből méri:
   - a hangszínt 1/24 oktávban,
   - a mikrofon és a szoba rezonanciáit (a felharmonikusoktól elválasztva),
   - az 50/60 Hz-es zúgást, a zajt és a szobazengést,
   - a közelhatást és a hangosan előjövő élességet,
   - a dinamikát és az S hangokat,
   - a behangolást (pl. A4 = 432 Hz), a hangnemet, az intonációt, a vibratót, és hogy rap-e vagy ének.
2. **Műfaji célprofil:** a választott preset stílusa (Natural, Pop, Ballad, Hyperpop, Trap/Rap, R&B, Rock,
   Lo-Fi, Distortion, Spoken) a hangfajtához igazítva, vagy a MATCH REFERENCE dala.
3. **Beállítás és ellenőrzés:** a felvételt lefuttatja a plugin valódi motorján, lemér, és javít. Így állítja be:
   - a tisztítást,
   - a 8 sávos EQ 1-et (rezonancia-vágás, zúgás-notch, dinamikus sávok, hangszín),
   - a De-Esser 1-et és a saját egységei sorrendjét (például a de-esser a kompresszor után),
   - a két kompresszort,
   - a tune-t,
   - a kimeneti szintet: a vokál ugyanolyan hangosan jön ki a láncból, mint ahogy bement (a limiter drive-ján át,
     így a plafon megmarad). A halkabb eredmény laposabbnak hallatszik, és minden A/B-t elveszít.

   Minden javítást külön kipróbál, és csak azt tartja meg, amelyik ténylegesen javít. A hangszínt a hang
   burkológörbéjén méri: magas hangnál a felharmonikusok közötti réseket nem próbálja kitölteni.
4. **AI REPORT:** pontszámok (hangszín, S hangok, dinamika, felvétel) és „ezt találtam → ezt állítottam be” sorok.
   Az AUTO STYLE stílust is javasol.

A felvétel a projekttel együtt mentődik. **Preset- vagy stílusváltáskor az AI újraszámol, nem kell újra
énekelni.** A **FIT AGAIN** gomb ugyanezt kézzel indítja. Az AI Assistant **INTENSITY** csúszkája azt
szabályozza, mennyire erősen érvényesüljön a stílus.

**Védőkorlátok:**
- az EQ sehol nem emel +12 dB-nél, és nem vág −12 dB-nél többet (egy bell legfeljebb +8 dB). Az otthoni
  felvételek a jelenléti tartományban gyakran 10–15 dB-lel sötétebbek egy kész vokálnál, ezt ki kell tudni emelni,
- a hangszín- és S-célok kész, profi vokál-stemeken vannak kalibrálva: a profi vokál sok levegőt tart meg, és az
  S-ek csak néhány dB-lel vannak a magánhangzók alatt (a túl erős de-esselés teszi laposra a hangot),
- a de-esser nem tompítja a magánhangzókat: a magánhangzók közepének magasai legfeljebb 1,5 dB-t veszíthetnek, és ezt
  az AI minden de-esser-változtatásnál (frekvencia, tartomány) újra ellenőrzi. Az air de-ess a fő küszöböt követi,
- a zajcsökkentés szelíd (legfeljebb 50%): az ének elfedi a zajt, az erős denoise pedig a hang levegőjét is elviszi.
  A szünetekben a gate dolgozik, de csak ha a küszöbe biztosan a zaj csúcsai fölé és a halk ének alá kerülhet,
- ha az EQ rontana, az AI semlegesre állítja,
- a zárolt (LOCK) modulokhoz nem nyúl,
- ha valami fizikailag nem érhető el, azt a riport őszintén jelzi (például túl sötét mikrofon).

További AI-funkciók:
- **AUTO** modulonként: az adott modult állítja be újra.
- **AI ASSISTANT**: stílus, intenzitás, effektmennyiség és szélesség.
- **MATCH REFERENCE**: egy dal (vagy a cappella) lesz az AI hangszín-célja.

## Presetek (44)

A **preset-böngészőben** (a preset nevére kattintva nyílik) szövegesen kereshetsz, és szűrhetsz kategóriára,
kedvencekre vagy a saját presetjeidre. Kategóriák: Pop · Hip-Hop & Trap · R&B · Rock & Alt · Lo-Fi & Indie ·
Distortion · Creative · Utility. Új presetek: Choir, Whisper Layers, Octave Stack, Wide Stereo Pop,
Rhythm Echo, Doubled Rock. A saját presetek helye: `Dokumentumok\VocalSlayer\Presets`. A presetek nem írják
felül a hangelemzést, a tisztítást, a hangnemet/skálát, az A4 referenciát és a zárolt modulokat.

## Latencia

Csak a láncban lévő modulok számítanak: Tune kb. 46 ms, Denoise kb. 43 ms, De-Click 2 ms, Limiter 5 ms (48 kHz-en). A standard lánc (Tune + Limiter) kb. 51 ms. Kikapcsolt modul nem változtat rajta.
Ezt az FL Studio kompenzálja. Tracking módban 0 ms.

## Felvétel AT2020-szal

48 V fantomtáp a Scarletten, 15–20 cm távolság, pop-szűrő, a gain zöldben (néha sárgában), és minél kevésbé
zengő szoba. A zajt a LEARN NOISE-zal lehet a legpontosabban eltávolítani: 2 másodperc csend, éneklés nélkül.

## Tesztek

- `build\VocalSlayerTest_artefacts\Release\VocalSlayerTest.exe` (16 szekció), többek között:
  - tune / pitch / formáns pontossága, a 4 harmónia-szólam (2,2 centen belül) és az A4 = 432 Hz,
  - EQ solo és follow, Smooth Soft/Hard,
  - limiter-stílusok (mind hallhatóan különbözik, soha nem lépik túl a plafont),
  - Rhythm delay és Feel, LRA, true peak, a stereoize mono-kompatibilitása, mono bass,
  - 44 preset,
  - CPU: minden bekapcsolva, a teljes, 11 egységes rackkel is (a 6 extra egység együtt kb. +1–2% egy magon).
- `build\VocalSlayerAiTest_artefacts\Release\VocalSlayerAiTest.exe` (90 ellenőrzés): szintetikus mély férfi-, magas
  női és rap-hangok, szándékosan elrontott felvételekkel:
  - rezonáns, sötét, vékony és boomy mikrofon, dobozos szoba, orrhang, halk felvétel,
  - 50/60 Hz-es zúgás, zengő szoba, zaj, éles S, clipping, 432 Hz-es behangolás.

  Az AI-nak meg kell találnia és ki kell javítania őket: a hibás felvételek eredménye 2 dB-en belül legyen a tiszta
  felvételéhez képest, az elérhető cél 2 dB-en belül. Minden stílus lefut, a védőkorlátok ellenőrzöttek, és
  „ne árts” tesztek is vannak (például a De-Click nem tompítja a fényes hangot).
  A rack is ellenőrzött:
  - mind a 11 egység bármilyen sorrendben tisztán szól,
  - az 50%-os MIX pontosan fele-fele párhuzamos keverés,
  - kétszer berakott egység egyszer számít,
  - az AI ugyanúgy illeszt, akármit teszel az egységei után, és a te egységeidhez nem nyúl.

  `VS_AI_VERBOSE=1` mellett minden döntés részletes számokkal látszik.
- `build\VocalSlayerSnapshot_artefacts\Release\VocalSlayerSnapshot.exe <mappa>`: képernyőkép minden nézetről
  (az AI REPORT és az élő ellenőrzőlista is), valamint az AI teljes útja a valódi pluginban:
  felvétel → háttér-illesztés → riport → mentés a projektbe → újraszámolás preset-váltáskor.
  A rack is ellenőrzött:
  - hozzáadás, törlés és visszavonás (undo),
  - a gyári láncok,
  - a saját lánc mentése és visszatöltése,
  - a 3.2-es projektek sorrendjének átvétele.
