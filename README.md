# RaceTrap 🏁

Start/cílová časomíra pro RC autíčka na ESP32 s kamerou.
Podporované desky: **ESP32-S3-WROOM CAM** (Freenove styl, 2× USB-C, výchozí) a **AI-Thinker ESP32-CAM**.
Kamera hlídá pomyslnou čáru. První průjezd spustí čas, další průjezd ho zastaví (nebo uzavře kolo).

## Jak to funguje

- **Detekce:** kamera běží v nízkém rozlišení (160×120, grayscale) kvůli max. FPS.
  Zpracovává se jen úzký svislý pruh obrazu = „čára“. Pruh se porovnává s pozadím
  (pomalu se adaptuje na změny světla). Když se změní dost pixelů, je to průjezd.
- **Ochrana proti dvojitému triggeru:** po průjezdu musí auto čáru opustit a uběhnout
  pauza po průjezdu (výchozí 2 s), než se čára znovu „nabije“.
- **Časomíra:** 1. průjezd = start, každý další = kolo. Po dosažení nastaveného počtu kol
  se stopne (výchozí 1 kolo = klasický start → stop).
- **Web UI:** přímo z ESP32 na `http://racetrap.local` (nebo IP ze sériové linky):
  živé stopky, historie kol, nejlepší kolo, pípnutí při průjezdu, kalibrace čáry s náhledem.

## Závodníci a výsledky

Jezdí se postupně jedním autem (kamera auta nerozliší).
1. Na záložce **Výsledky** přidej závodníky.
2. Na záložce **Závod** vyber, kdo jede, a jeď. Dokončená jízda (po nastaveném počtu kol) se uloží k závodníkovi.
   V režimu ∞ kol se jízda uloží tlačítkem Nový závod nebo Další.
3. Tlačítko **Další: jméno** předá auto dalšímu v pořadí a připraví novou jízdu.
4. Výsledková tabulka řadí podle nejlepšího kola nebo nejlepší jízdy, ukazuje průměr kola a počet jízd.
   Výsledky přežijí restart. Jde smazat poslední jízdu nebo vše.

V Home Assistantu přibudou senzory **Závodník** (kdo jede) a **Vede** (nejrychlejší kolo).

## Přesnost (upřímně)

Kamera dá cca 25–50 fps → rozlišení **±20–40 ms**. Na domácí závody stačí.
Pro setiny sekundy je lepší levná IR závora na GPIO (možné rozšíření).

## Zprovoznění

1. Nainstaluj [PlatformIO](https://platformio.org/) (VS Code extension nebo `pip install platformio`).
2. `cp include/secrets.example.h include/secrets.h` a vyplň Wi-Fi.
   Bez toho ESP32 vytvoří vlastní AP **RaceTrap** (heslo `racetrap123`), UI pak na `http://192.168.4.1`.
3. Flash:
   - **ESP32-S3 CAM:** USB-C kabel do nativního portu **USB/OTG** (port USB-UART s CH343 na macOS kazí nahrávání), `pio run -t upload` (env `esp32s3cam` je výchozí).
   - **AI-Thinker:** USB-TTL převodník, GPIO0 na GND při flashování, `pio run -e esp32cam -t upload`.
4. `pio device monitor` ukáže čip, PSRAM, typ kamery (PID) a IP adresu.

## Kam a jak kameru položit

- **Z boku trati, kolmo na směr jízdy**, ideálně nízko (5–20 cm nad zemí). Pak v obraze vidíš hlavně trať a lidi za ní jdou mimo hlídaný pruh.
- **Pozadí za čárou má být klidné** (zeď, bedna, karton). Žádné okno, televize ani místo, kudy chodíš.
- **Světlo stálé a dostatečné.** Při šeru se prodlouží expozice, auto se rozmaže a klesne FPS.
- **Vzdálenost:** tak, aby šířka trati zabrala zhruba polovinu až dvě třetiny obrazu. Moc blízko = auto je rozmazané, moc daleko = auto zabere jen pár pixelů.

### Rychlé auto a FPS

Kamera vidí auto jen v jednotlivých snímcích. Příklad: auto jede 10 m/s (36 km/h) a kamera dává 30 fps, takže se mezi snímky posune o **33 cm**.
Aby ho čára nemohla „přeskočit“, musí platit **délka auta + šířka pruhu > posun za snímek**. U 30cm auta proto nastav pruh aspoň ~10 cm ve skutečnosti (podle vzdálenosti kamery to je víc pixelů). Širší pruh přesnost času nezhorší.
Přesnost jednoho průjezdu je ±1 snímek (~30 ms). U kola 3–7 s to je pod 1 %.

## Kalibrace

1. Kameru dej z boku trati, kolmo na směr jízdy.
2. V UI klikni do náhledu na místo, kde má být čára.
3. Nech projet auto a sleduj sloupec „aktivita“: má při průjezdu výrazně přeskočit práh, v klidu být u nuly.
4. Když detekce chytá i člověka za autem:
   - ořízni čáru jen na trať (**Horní/Dolní okraj čáry**), ideálně s kamerou nízko nad zemí,
   - zapni **Max. velikost objektu** (noha/člověk zakryje víc čáry než auto),
   - zapni **Max. doba na čáře** (auto projede rychle, člověk pomalu; zkus 300–500 ms).
   S filtry se průjezd potvrdí až po opuštění čáry, ale čas se počítá od vjezdu, takže přesnost se nemění.
5. Záložka **Log** v Kalibraci ukazuje posledních 16 průjezdů: verdikt (započítáno / moc velké / moc dlouho /
   slabé / během pauzy / zůstalo stát), zakrytí čáry, dobu na čáře, výšku objektu ve snímku a snímek
   z okamžiku největšího zakrytí. U každého je návod, co upravit. Zapisují se i „skoro průjezdy“
   (aktivita nad polovinou prahu), takže je vidět i to, co detekce nechytla.

## Plán

- [x] Scaffold (PlatformIO, Arduino, esp32-camera)
- [x] Detekce čáry + časomíra + web UI
- [ ] MQTT + Home Assistant auto-discovery
- [ ] (volitelně) IR závora pro vyšší přesnost

## Vývoj

- Logika detekce a časomíry je v `lib/racetrap/` (čisté C++, bez Arduina) a testuje se na PC: `./test/host/run.sh`.
- CI (GitHub Actions) spouští testy a build firmwaru na každý PR.
