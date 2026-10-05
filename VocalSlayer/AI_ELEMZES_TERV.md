# VocalSlayer AI – az ANALYZE VOICE továbbfejlesztése (terv)

**Állapot (2026-09-27, v3.1.0):** az 1–4. fázis és a 6. fázis nagy része kész, 77 AI-teszt és 83 motor-teszt hibátlan. A még nyitott pontok alább jelölve.

**Cél:** a kb. 15 másodperces éneklés után az AI a teljes láncot a hanghoz, a felvételhez és a választott műfajhoz
állítsa be, mért és ellenőrzött eredménnyel. Ne csak nagyjából.

**Eladásra szánt termék.** Bármilyen hangra, mikrofonra, szobára és nyelvre működnie kell. A vásárló csak
énekel, és a program maga dönti el, mi a legjobb. Semmit nem kell tudnia, hallgatnia vagy hangolnia.
Minden kalibráció és ellenőrzés a fejlesztés során, a mi oldalunkon történik (lásd 3. és 7. fázis).

---

## 1. Mit tud most az elemzés (őszinte helyzetkép)

| Terület | Most | Hiányosság |
|---|---|---|
| Rögzítés | Csak statisztikát gyűjt (sávteljesítmények, F0-lista, 20 ms-os szintek). A hangot nem tárolja. | Utólag semmit nem lehet újramérni vagy kipróbálni. Műfajváltáskor újra kell énekelni. |
| Spektrum | 1/6 oktávos átlag minden aktív hangról (vokálisok, S-ek, légzés együtt). | Pontatlan. Az S-ek és a légzés meghamisítja a hangszínt. |
| Célgörbe | **Egyetlen, fix „vokál” görbe**, műfajtól és hangfajtától függetlenül. | Egy trap-, egy ballada- és egy rockvokál teljesen más hangszínt kíván. |
| EQ | Csak a 4 széles „tone match” régió (±5 dB). **A 8 sávos EQ-hoz nem nyúl.** | Nincs pontos, keskeny, sebészi korrekció. |
| Rezonanciák | Legfeljebb 3, 1/6 oktávos felbontással, csak a Tame kapja meg. | Nem választja szét a mikrofon/szoba rezonanciáit a hang felharmonikusaitól. |
| Dinamika | A két kompresszornak csak a threshold-ját állítja (percentilisekből). | Ratio, attack, release, stílus, párhuzamos mix: nem igazodik a hanghoz. |
| De-esser | Csak a frekvenciát méri. A threshold fix −7 dB. | Nem méri, mennyire éles az S. |
| Hibák | Van zajszint, gate és plozív. | Nincs zúgás- (50 Hz), clipping-, közelhatás-, szobazengés- és behangolás-mérés (A4 ≠ 440). |
| Ellenőrzés | **Nincs.** Beállít, de nem nézi meg, mi lett az eredmény. | Nincs visszacsatolás, nincs „célba ért?” mérés. |
| Műfaj | Az Analyze műfajfüggetlen. Az Assistant presetet tölt, és utána felülírja néhány modul AUTO-jával. | A műfaj és a hang nem egyszerre, egymással összehangolva számít. |

---

## 2. A megoldás lényege: „mér → dönt → kipróbál → ellenőriz”

Így dolgozik egy profi keverőmérnök is: meghallgatja, eldönti, beállítja, újrahallgatja, és korrigál.
Az AI ugyanezt csinálja, mérhetően:

1. **Felvesz:** a kb. 15–30 másodperc éneklést eltárolja nyers hangként (48 kHz-en kb. 6 MB, csak memóriában).
2. **Mélyelemzés:** hangonként és időben szétválogatja a felvételt (vokális, S, légzés, csend, plozíva),
   és mindent külön mér.
3. **Célprofil:** a választott műfaj és a hangfajta alapján kiválasztja, milyen legyen a kész vokál
   (hangszín, dinamika, sziszegés, fényesség, tér).
4. **Döntés + optimalizálás:** kiszámolja a paramétereket, majd **a valódi VocalEngine-en offline lefuttatja
   a felvételt**, lemérik az eredményt, és addig finomít, amíg a célt el nem éri.
5. **Jelentés:** megmutatja, mit talált, mit állított, és a mérés szerint mennyire lett jó (előtte/utána).
   Minden javaslat egyenként elfogadható vagy elvethető.

A felvett hang miatt **műfajváltáskor nem kell újra énekelni**: az AI a tárolt felvételen pár másodperc alatt
újraszámol.

### Miért nem „neurális háló” az alap?

- Egy tanított modell csak annyira jó, amennyire a tanítóadat. Profi, jogtiszta „nyers vokál → kész vokál”
  párokból nagy adatbázis kellene, ilyen most nincs.
- A mérés + szakértői szabályok + optimalizáló megoldás **mérhető, magyarázható, offline fut, és tesztelhető**.
  Minden döntésnél látszik, miért született.
- Az architektúrát úgy készítem elő, hogy később egy kis neurális modell (ONNX / RTNeural) beköthető legyen a
  döntési lépésbe (lásd 8. fázis).
- Internetes AI-t (felhőt) nem teszek bele: a plugin legyen offline, azonnali, és ne küldje el sehova a hangodat.

---

## 3. Fázisok

### 1. fázis – Rögzítés és élő minőség-visszajelzés
- [x] A nyers hang eltárolása (mono, max. 30 s), plusz ha be van kötve, a beat (sidechain) is.
- [ ] **Adaptív hossz:** addig figyel, amíg elég anyag nincs (min. 12 s éneklés, legyenek magas és mély *(Részben: 15 s éneklésig figyel, szünetekkel együtt legfeljebb 45 s-ig; a lefedettséget az ellenőrzőlista mutatja.)*
      hangok, S-ek és egy kis csend), de legfeljebb 30 másodpercig.
- [x] Élő ellenőrzőlista az Analyze alatt: ✓ jó szint · ✓ nincs torzítás · ✓ elég éneklés · ✓ S hangok ·
      ✓ csend a zajméréshez · ✓ hangterjedelem.
- [ ] Figyelmeztetések, amelyek azonnal megjelennek: „túl halk – emeld a gaint a Scarletten”, „clipping”, *(Részben: a szint, a túl forró jel és a clipping élőben látszik; a közelhatás és a zúgás a riportban jelenik meg.)*
      „túl közel a mikrofonhoz (erős mély)”, „zúgás 50 Hz-en”.

### 2. fázis – Mélyelemzés (háttérszálon, a felvett hangon)
**Szegmentálás** (10 ms-os keretenként): csend / zaj · zöngés hang · S és más zöngétlen hang · légzés · plozíva · kattanás.

**Hangszín**
- [x] Hosszú távú spektrum **csak a zöngés részekből**, 1/24 oktáv felbontásban.
- [x] Külön spektrum az S hangokra, a légzésre és a zajra.
- [ ] Formánsok (LPC): a hang karaktere, orrhang (1 kHz környéke), dobozosság (300–600 Hz). *(Még nincs külön LPC; az orrhangot és a dobozosságot a célgörbés illesztés és a dinamikus tisztítók kezelik.)*
- [x] Közelhatás: a mély túltengése a hangfekvéshez képest (AT2020-nál közelről jellemző).
- [x] Élesség 2–5 kHz-en, **dinamikusan is**: csak hangosan éneklve éles, vagy mindig? (Ebből dől el,
      hogy statikus vagy dinamikus EQ-sáv kell.)
- [x] Levegő-hiány 10 kHz felett.

**Rezonanciák**
- [x] 1/48 oktáv felbontás, **időbeli állandósággal**: a mikrofon/szoba rezonanciája fix frekvencián szól,
      miközben a hangmagasság változik. A hang felharmonikusai viszont mozognak, így szétválaszthatók.
- [x] Rezonanciánként: frekvencia, szélesség (→ Q), mérték, és hogy állandó vagy csak hangosan jön elő.

**Felvételi hibák**
- [x] Zúgás 50/60 Hz és felharmonikusai (→ notch-sávok), DC, clipping-számláló.
- [ ] A zaj típusa (szélessávú sziszegés, ventilátor, zúgás) → denoise mód és erősség. *(Részben: a szünetekből tanult zajlenyomat a pontos zajtípust követi; külön típusnév nincs.)*
- [x] Szobazengés becslése (lecsengés a frázisok végén, direkt/zengő arány) → De-Room.

**Dinamika**
- [x] Rövid távú hangosság-eloszlás, crest-faktor, LRA a vokálon.
- [x] Szótagonkénti hangindítás-meredekség (tranziensek) → kompresszor attack.
- [x] Frázisok közti hangerő-ingadozás → Ride, illetve a 2 fokozatú kompresszió megosztása.

**Sziszegés, plozívák, légzés**
- [x] Az S-ek hangereje a magánhangzókhoz képest (dB), S-frekvencia és sávszélesség → de-esser frekvencia,
      threshold, range és mód.
- [x] Plozívák energiája → Plosive. A légzés hangereje a hanghoz képest → Breath.

**Hangmagasság**
- [x] **Behangolás mérése:** az ének A4-e (pl. 432 Hz vagy 443 Hz) → Tune referencia.
- [x] Hangnem (a behangoláshoz igazítva), intonáció-pontosság (a centeltérés eloszlása) → tune mennyiség
      és sebesség.
- [x] Vibrato sebessége és mélysége → Vibrato és Humanize beállítás. Legato vagy staccato stílus → Flex.

### 3. fázis – Műfaji célprofilok
Minden presethez / stílushoz egy mérhető **célprofil**:
- [x] Hangszín-célgörbe (1/3 oktáv), **hangfajtánként eltolva** (mély férfi … magas női hang).
- [x] Dinamika-cél: crest-faktor, LRA, a kompresszió mértéke és karaktere (pl. trap: szoros, FET;
      ballada: lágy, opto, párhuzamos).
- [x] Sziszegés-cél (S/magánhangzó arány), fényesség (levegő), mély-tartalom.
- [ ] Effekt-cél: delay/reverb típusa, mennyisége és időzítése a tempóhoz, szélesség. *(Részben: a delay/reverb időzítése a tempóból jön; a mennyiségük a preset és az Assistant EFFECTS csúszkája.)*
- [x] A célprofilokat a jól ismert profi keverési gyakorlatból és méréseinkből állítom össze, a gyárban
      (a fejlesztés során). A vásárlónak nincs vele dolga.
- [ ] **Automatikus stílusválasztás („AUTO STYLE”):** ha a vásárló nem választ stílust, az AI javasol egyet. *(Részben: a felvételből javasol (rap / ének / ballada / rock), a riportban egy gombbal kipróbálható; beat-elemzés még nincs.)*
      Ennek alapja:
      - rap vagy éneklés (a zöngés arányból és a hangmagasság stabilitásából),
      - tempó,
      - ha a beat a sidechainen van: annak hangszíne (mély, fényes, sűrű) és energiája,
      - a hangfajta.
      A javaslatot egy kattintással el lehet fogadni vagy felül lehet bírálni.
- [ ] **Saját cél referenciából:** a MATCH REFERENCE továbbfejlesztése. Egy vagy több kedvenc *(Részben: a MATCH REFERENCE az AI célgörbéje lett, és újraszámoláskor is megmarad; presetként még nem menthető.)*
      a cappellából saját célprofil készül, és ez presetként elmenthető.

### 4. fázis – Döntés és optimalizálás
- [x] **8 sávos EQ automatikus beállítása** (eddig kimaradt):
  - rezonanciák → keskeny, szükség esetén dinamikus vágások,
  - közelhatás, sárosság, dobozosság → széles vágás a mért helyen és szélességgel,
  - élesség → dinamikus sáv, ha csak hangosan jön elő,
  - levegő és testesség → shelf,
  - zúgás → notch.
  A sávkiosztás legkisebb négyzetes illesztéssel történik a célgörbéhez, korlátokkal: kevés sáv, inkább
  vágás, mint emelés, maximális gain, értelmes Q.
- [x] **Kompresszorok:** threshold, ratio, attack, release, stílus és párhuzamos mix úgy, hogy a mért
      crest-faktor és LRA a műfaji célba essen, a gain reduction pedig ne lépje át a műfaji határt.
- [x] **De-esser:** threshold és range úgy, hogy az S/magánhangzó arány a célba essen, és a magánhangzók
      ne sérüljenek.
- [x] **Tisztítás:** denoise, de-room, gate, breath, plosive és click a mért értékekből, a lehető
      legkisebb beavatkozással.
- [x] **Tune:** A4 referencia, hangnem, sebesség, humanize, flex és vibrato a mért intonációból és a műfajból.
- [x] **Zárt hurok:** a felvételt a valódi VocalEngine-en offline lefuttatja, lemér (spektrum, dinamika,
      sziszegés, loudness), és korrigál. 2–4 kör, célidő: **legfeljebb 5 másodperc** az éneklés után.
- [ ] Output: a limiter és a kimeneti szint a műfaji loudness-célhoz. *(Még nincs: a limiter a preset szerint marad, és védelemként működik.)*

### 5. fázis – Beathez illesztés (ha a beat a sidechainen van)
- [ ] A beat spektruma → hol takarja a vokált (maszkolás) → finom presence-korrekció és SIT-fókusz.
- [ ] A vokál és a beat hangerőaránya a műfaj szerint (pl. rap: elöl, ambient: benne a zenében).
- [ ] Tempó → delay- és reverb-időzítés (ez részben már megvan).

### 6. fázis – Felület
- [x] Az Analyze alatt: élő ellenőrzőlista és figyelmeztetések (1. fázis).
- [ ] **Eredmény-panel:** „Ezt találtam → ezt állítottam be” sorokkal, például: *(Részben: az AI REPORT panel kész; a soronkénti ki/be kapcsolás és az előtte/utána meghallgatás még hátravan.)*
      *„Rezonancia 2,4 kHz-en (+6 dB) → EQ 5. sáv −4,5 dB, Q 9, dinamikus”.*
      Soronként be/ki kapcsolható, és előtte/utána meghallgatható.
- [x] Célba-érés kijelző: hangszín / dinamika / sziszegés / loudness, mindegyik egy 0–100%-os pontszámmal.
- [x] **Műfajváltás újraéneklés nélkül:** stílust vált, és a tárolt felvételen újraszámol.
- [x] Basic módban továbbra is egy gomb. A részletek a Pro módban.

### Biztonsági korlátok (hogy soha ne rontson)
- [x] Minden döntéshez **megbízhatósági érték**. Ha a mérés bizonytalan (kevés éneklés, nagy zaj, furcsa
      jel), az AI óvatosabb, biztonságos alapértékeket használ, és ezt ki is írja.
- [x] Korlátok: legfeljebb ennyi dB vágás/emelés sávonként, legfeljebb ennyi gain reduction, nem vág bele a
      magánhangzókba, nem tüntet el légzést teljesen.
- [x] Az előtte/utána összehasonlítás mindig azonos hangerőn történik, hogy a hangosabb ne tűnjön jobbnak.
- [x] Ha a zárt hurok végén egy modul rosszabb eredményt ad, mint kikapcsolva, az AI kikapcsolja.

### 6b. fázis – Átrendezhető lánc (a felhasználó kérése, 2026-09-27)
- [x] A Pro modullistában húzással (drag & drop) átrendezhető a lánc, mint a DAW-okban a pluginok.
- [x] Átrendezhető blokkok: EQ, De-Esser, Dynamics (kompresszorok), Grit / Exciter.
- [x] Fix pontok, hogy ne lehessen hibás láncot építeni: a tisztítás és a hangmagasság-motor az elején,
      a sztereó / delay / reverb / limiter a végén.
- [x] Az AI maga is választ sorrendet (a hanghoz és a műfajhoz): minden jelölt sorrendet lemér a valódi
      láncon, és csak a jobbat tartja meg.
- [x] Kész a 3.2-ben: Chain Order paraméter (24 sorrend), húzás a modullistában, jobb klikk menü,
      az AI 3 szakmai alternatívát mér le, a kézi sorrendet megtartja. (A tegnapi De-Ess Position kapcsolót ez váltotta ki.)

### 7. fázis – Minőségbiztosítás
- [x] **Szintetikus teszthangok ismert hibákkal:** rezonancia ismert frekvencián, 50 Hz-es zúgás, túl éles
      S, közelhatás, szobazengés, rossz behangolás. Az AI-nak meg kell találnia és ki kell javítania őket.
- [x] Mérhető elvárások:
  - rezonancia-frekvencia 1/12 oktávon belül,
  - A4-becslés ±1 Hz,
  - hangszín a feldolgozás után a célgörbétől legfeljebb ±1,5 dB-re (1/3 oktáv, 150 Hz – 12 kHz),
  - S/magánhangzó arány ±1 dB,
  - crest-faktor és LRA a műfaji tartományban,
  - az elemzés legfeljebb 5 s.
- [ ] **Sokféle hang tesztkorpusza:** mély és magas férfi- és női hang, rap és ének, több nyelv, többféle
      mikrofon (kondenzátor, dinamikus, USB, headset, telefon), többféle szoba. Forrásai:
      - kereskedelmi célra is használható licencű, nyilvános beszéd- és énekadatbázisok (pl. CC BY licencűek),
        csak tesztelésre, a pluginba nem kerülnek bele,
      - ezekből mesterségesen létrehozott rossz felvételek (zaj, zúgás, zengés, közelhatás, torzítás,
        telefonhang).
- [ ] Elvárás: **minden** tesztfelvételen teljesüljenek a fenti mérhető célok. Egyetlen hangtípusra sem
      lehet rosszabb az eredmény, mint az AI nélkül.
- [ ] Vak meghallgatásos ellenőrzés (A/B, azonos hangerőn) több hallgatóval, a kiadás előtt.

### 8. fázis (opcionális, később) – Tanuló modell
- [ ] Ha lesz elég jogtiszta adat (nyers + profi feldolgozott vokálpárok, pl. szabad multitrack-gyűjtemények
      licencellenőrzéssel), egy kis neurális modell finomíthatja a döntéseket. A modell a pluginban fut
      (ONNX / RTNeural), offline.
- [ ] Az optimalizáló és a mérések megmaradnak: a modell csak javaslatot ad, a zárt hurok ellenőrzi.

---

## 4. Sorrend és ráfordítás

| # | Fázis | Súly |
|---|---|---|
| 1 | Rögzítés + élő visszajelzés | közepes |
| 2 | Mélyelemzés | **nagy** |
| 3 | Műfaji célprofilok | nagy (plusz a te hallásod) |
| 4 | Döntés + optimalizálás + zárt hurok | **nagy** |
| 5 | Beathez illesztés | közepes |
| 6 | Eredmény-panel, műfajváltás újraéneklés nélkül | közepes |
| 7 | Tesztek | közepes, végig párhuzamosan |
| 8 | Tanuló modell | opcionális, később |

Az 1–4. fázis után már érezhető az ugrás (8 sávos EQ, valódi dinamika, ellenőrzött eredmény).
Az 5–6. teszi kényelmessé és teljessé.

## 5. A fejlesztés során (nem a vásárlónak)
- Valódi felvételek (a saját AT2020-as hangod is) egy tesztkészlet részeként, a sok más hang mellett.
- Egy végső, vak meghallgatásos jóváhagyás a műfaji profilokról, a kiadás előtt.

## 6. Az eladáshoz külön ellenőrizendő
- **JUCE licenc:** kereskedelmi eladáshoz a bevételtől függő JUCE-licenc vagy az AGPL feltételei szükségesek.
- **VST3 SDK licenc** (Steinberg): a feltételeket ellenőrizni kell.
- A presetek és a stílusok neve ne tartalmazzon védjegyet vagy előadónevet.
- Tesztadatbázisok: csak kereskedelmi célra is engedélyezett licencű adatot használunk.
- Nem szállítunk szerzői jog által védett hangot a pluginnal.
