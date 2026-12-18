# Octavia 3 TDI Dash

Un bord digital care numai citeste, pe un ESP32-S3 cu ecran tactil de 5 inci. Intreaba ECU-ul motorului prin mufa OBD si arata turatia, viteza, treapta, temperaturile, starea filtrului de particule (DPF), consumul si trip-urile. A fost facut pentru o Skoda Octavia 3 (2016) cu 2.0 TDI CRMB si cutie manuala, apoi a mers la drum cu un 1.6 TDI CXXB si cutia automata DQ200; vezi [Motoare si cutii](#motoare-si-cutii).

[English](README.md) | [Siguranta](docs/ro/SIGURANTA.md) | [Ce este nou: V13.10](docs/ro/V13.10.md) | [Cum este facuta V13](docs/ro/V13.0.md) | [Cereri si formule](docs/ro/PARAMETRI.md) | [Changelog, in engleza](CHANGELOG.md) | [Credite](docs/ro/CREDITE.md)

![Pagina principala](docs/images/ro/main.png)

> [!WARNING]
> Este un proiect de hobby, nu un instrument omologat. Nu il folosi ca singura indicatie a vitezei si nu umbla la el in mers. Citeste [SIGURANTA](docs/ro/SIGURANTA.md) inainte sa o legi. Il folosesti pe raspunderea ta.

| Placa, cu valori inventate (demo) | Spatele, cu alimentarea (+, -) si firele CAN (L, H); vezi [Componente](#componente) inainte sa o legi |
| --- | --- |
| ![Placa, din fata](docs/photos/board_front.jpg) | ![Placa, din spate](docs/photos/board_back.jpg) |

## Ce face

- **Pagina principala:** turometru, viteza, treapta calculata (6 la cutia manuala, 7 la cea automata), 8 valori alese din Setari, 7 martori.
- **Recunoaste masina** (V13.9): dupa codul motorului, listele ECU-ului, VIN si cutie. Pe pagina Status scrie, de exemplu, "Skoda Octavia 3, 2016, 2.0 TDI CRMB, manuala". VIN-ul nu apare niciodata pe ecran.
- **DPF:** funingine, cenusa, presiune si distanta de la ultima regenerare, cu un verdict colorat la motorul pentru care sunt scrise limitele. Cat tine o regenerare, o flacara albastra sta in antetul fiecarei pagini, iar pagina principala iti cere sa nu opresti motorul. Nicio pagina nu se deschide singura.
- **Regenerari:** lista ultimelor, cu durata, distanta, funinginea si temperatura maxima.
- **Temperaturile de evacuare**, cu limitele fiecarui senzor.
- **Trip-uri:** acum, A si B, cu un istoric care se poate goli; consumul este estimat din debitul de aer si lambda.
- **Jurnal pe card microSD** (CSV) si captura traficului CAN, pe card sau prin USB. De la V13.9 incep cu masina si cu VIN-ul ei: vezi [VIN-ul tau este in jurnalele tale](#vin-ul-tau-este-in-jurnalele-tale). De la V13.10 toate numele din aceste fisiere sunt in engleza, in orice limba ar fi ecranul; [tools/log_names](tools/log_names/README.md) rescrie un jurnal mai vechi cu numele noi.
- **Fara masina** arata ultimele valori reale, gri, cu data lor. Viteza, turatia si presiunea vechi nu se arata niciodata.
- **Wi-Fi**, oprit pana il pornesti tu: ceasul se potriveste singur, PC-ul vede valorile live fara cablu, copiaza jurnalele si propune versiuni noi, care se instaleaza numai dupa ce apesi "Instaleaza" pe placa. Jurnalele se copiaza si prin cablul USB, fara Wi-Fi.
- **Demo:** numai din Setari; trece o data prin pagini cu valori inventate si spune asta.
- **Ascultare:** nu trimite nimic, deci VCDS poate fi folosit in acelasi timp.
- Romana si engleza pe ecran; porneste in romana, iar limba se schimba din **Meniu > Setari**.

| Masina | DPF | Trip |
| --- | --- | --- |
| ![Masina](docs/images/ro/car.png) | ![DPF](docs/images/ro/dpf.png) | ![Trip](docs/images/ro/trip.png) |
| **Setari** | **Evacuare** | **Incarcarea placii** |
| ![Setari](docs/images/ro/settings.png) | ![Evacuare](docs/images/ro/egt.png) | ![Incarcarea placii](docs/images/ro/load.png) |

| O regenerare in curs | Ce arata pagina principala |
| --- | --- |
| ![Mesajul de regenerare](docs/images/ro/regeneration.png) | ![Locurile paginii principale](docs/images/ro/places.png) |
| **Alegerea unei valori** | **Data si ora** |
| ![Lista de valori](docs/images/ro/values.png) | ![Data si ora](docs/images/ro/clock.png) |
| **Fara masina: ultimele valori reale** | **Regenerari** |
| ![Ultimele valori](docs/images/ro/last_values.png) | ![Lista regenerarilor](docs/images/ro/regenerations.png) |
| **Conexiune: Wi-Fi, PC-ul, jurnalele** | **Aplicatia de PC** |
| ![Pagina Conexiune](docs/images/ro/connection.png) | ![Aplicatia de PC](docs/images/ro/pc_app.png) |

Cele doua poze arata placa adevarata. Celelalte imagini ale ecranului vin dintr-un simulator pe PC, care nu este publicat. Valorile si numele de retele din toate imaginile sunt inventate.

## Motoare si cutii

| | 2.0 TDI CRMB | 1.6 TDI CXXB |
| --- | --- | --- |
| ECU-ul motorului | Bosch EDC17C64 | neidentificat |
| Cutia | manuala, 6 trepte | DQ200 G2, automata, 7 trepte |
| Incercat pe masina | V13.2: 28 km, o regenerare intreaga | V13.6: un drum; V13.7 a fost scrisa dupa jurnalele lui |
| Turatie, viteza, apa, admisie, rampa, evacuarea inainte de turbo si inainte de DPF | da | da |
| Evacuarea dupa DPF | da | nu, motorul nu da o valoare |
| Funingine, cenusa, distanta de la regenerare, regenerare in curs | da | da, la alti identificatori; placa ii gaseste singura |
| Treapta | calculata, 1-6 | calculata, 1-7; V13.9 intreaba cutia si arata treapta ei dupa ce s-a potrivit cu cea calculata (neconfirmat). R, N si P nu se arata |
| Consumul si trip-urile | da, o estimare | de la V13.7 incolo; inca neconfirmate pe masina |
| Temperatura uleiului | da | ECU-ul motorului o refuza; V13.9 o cere bordului (neconfirmat) |
| Presiunea pe filtru | da | nu, refuzata |
| Cuplu, EGR (numai in jurnal) | da | nu |
| Culorile si verdictul la DPF si evacuare | facute pentru acest motor | niciunul de la V13.9: valori albe, "Fara limite pentru acest motor". Pana la V13.8 se aplicau, gresit, limitele de la CRMB |

Placii nu i se spune nimic: intreaba motorul ce ofera, incearca pe rand identificatorii cunoscuti si recunoaste cutia automata dupa calculatorul ei. De la V13.9 citeste si codul motorului si VIN-ul, iar fiecare motor cunoscut are o fisa in `Dashboard_5B/src/vehicle.cpp`: [V13.9](docs/ro/V13.9.md). La alt motor poate arata mai putin, sau nimic, si nu arata culori. Toti identificatorii sunt in [PARAMETRI](docs/ro/PARAMETRI.md).

## Stadiul proiectului

| Parte | Stadiu |
| --- | --- |
| V13.10 | **deocamdata numai pe PC**, ca V13.9, de la care porneste: aceleasi cadre trimise si aceleasi valori, comparate pe drumuri simulate si inregistrate; difera numai numele scrise in fisiere |
| V13.9 | **deocamdata numai pe PC**: testele, un ECU simulat si un simulator al ecranului. Nu a rulat pe placa sau pe o masina. Cererile ei catre bord si catre cutia automata folosesc identificatori din liste publice, la care nu am vazut inca un raspuns |
| V13.8 pe placa, pe birou | copiaza jurnalele prin cablu cu cam 425 KB pe secunda, aceiasi octeti, cu captura pornita, dar fara masina; intra singura inapoi in reteaua Wi-Fi |
| V13.7, V13.8 pe masina | inca nu; drumul lui 1.6 TDI a fost redat pe PC: cutia si treptele sunt recunoscute |
| V13.6 pe placa, pe birou | 40 de minute fara reporniri, intr-o retea Wi-Fi. Cu un ECU simulat, pagina principala are cam 18 imagini pe secunda, 14 cand se schimba toate valorile; niciun cadru CAN pierdut |
| V13.6 pe masina | un drum cu 1.6 TDI CXXB; valorile live prin Wi-Fi cu tot traficul masinii nu sunt incercate |
| V13.2 pe masina | doua drumuri cu 2.0 TDI CRMB, 28 km, unul cu o regenerare intreaga; fara pierderi pe CAN |
| Consumul | o estimare; compar-o cu pompa |
| Valorile DPF | identificatori din liste publice pentru motoare inrudite; [PARAMETRI](docs/ro/PARAMETRI.md) spune care sunt confirmati |
| Treptele | calculate. Manuala, 1-6: masurate, cu cel mult 2 % diferenta (putine citiri in 5 si 6). Automata, 2-7: cel mult 1,3 %; a 1-a este cu 4-5 % mai jos |
| Alta masina sau alt motor | neincercate |

## Din ce este facut

| Parte | Ce |
| --- | --- |
| Placa | Waveshare ESP32-S3-Touch-LCD-5B: ESP32-S3-WROOM-1-N16R8, doua nuclee la 240 MHz, 16 MB flash, 8 MB PSRAM |
| Ecranul | 5 inch, 1024 x 600, magistrala RGB; touch GT911 |
| Tot pe placa | transceiver CAN, loc de microSD, ceas PCF85063A, iesiri CH422G |
| Programul placii | C++, nucleul Arduino pentru ESP32 3.3.12 (ESP-IDF 5.5), FreeRTOS |
| Biblioteca ecranului | LVGL 8.4.0, cu ESP32_Display_Panel 1.0.5 |
| Nucleele | ecranul si ECU-ul pe unul, Wi-Fi si cardul pe celalalt |
| Reteaua | HTTP in reteaua de acasa, cereri semnate cu HMAC-SHA256; ora prin SNTP |
| Aplicatia de PC | Python 3.12, numai biblioteca lui standard; HTML, CSS si JavaScript fara framework-uri |
| Testele | 43 de programe C++ si 251 de teste Python, toate pe PC |

## Componente

- [Waveshare ESP32-S3-Touch-LCD-5B](https://www.waveshare.com/esp32-s3-touch-lcd-5.htm): varianta de 1024 x 600 ("Upgraded Ver" pe pagina), cu CAN, microSD si ceas PCF85063A.
- O mufa OBD cu trei fire si o alimentare care se opreste odata cu contactul.
- Optional: un card microSD; un fir prin care programul poate schimba lumina ecranului, vezi [V13.0](docs/ro/V13.0.md#luminozitatea).

| Placa | Mufa OBD |
| --- | --- |
| `CAN_H` | pinul 6 |
| `CAN_L` | pinul 14 |
| `GND` | pinul 4 sau 5 |

Tine **terminatorul de 120 ohm al placii pe OFF**: masina il are pe al ei. Nu alimenta placa din 12 V permanent: cererile ei pot tine treaza reteaua masinii si descarca bateria.

> [!WARNING]
> **Nu lega niciodata in acelasi timp + de la mufa OBD si cablul USB la un PC.** Inainte sa bagi cablul USB, scoate firul + din borna `VIN` si izoleaza-i capatul; placa merge atunci din USB, iar `GND`, `CAN_H` si `CAN_L` raman legate. Alimentata din 12 V, convertorul ei pune cei 5 V ai lui pe aceeasi linie cu mufa USB, deci poate impinge curent in portul PC-ului. Daca vrei sa lasi +, foloseste Wi-Fi in loc de cablu.

## Ce trimite catre masina

| Cadru | Catre | De ce |
| --- | --- | --- |
| Mode `01` | `7DF` | valori standard |
| `22` | `7E0` | citeste valori dintr-o lista fixa |
| `10 03`, `3E 80`, `10 01` | `7E0` | deschide, pastreaza si inchide sesiunea extinsa; se poate opri din Setari |
| confirmari de receptie | `7E0` | primeste raspunsurile lungi |
| `22 F1AD`, o data | `7E0` | codul motorului (V13.9) |
| `09 02`, o data | `7DF` | VIN-ul, descifrat pe placa (V13.9) |
| `22 202F` | `714`, bordul | temperatura uleiului, numai la motorul care nu o da (V13.9, neconfirmat) |
| `22 3816`, `22 102B`, `22 102C` | `7E1`, cutia automata | treapta si temperaturile ambreiajelor, numai cand raspunde aceasta cutie (V13.9, neconfirmat) |

Bordul si cutia primesc numai aceste cereri de citire: nicio sesiune, niciun alt serviciu, nicio confirmare de receptie. Pentru o placa ce vorbeste numai cu motorul, foloseste V13.8.

Nu exista cod pentru scriere, codare, stergerea erorilor, rutine, reporniri sau acces de securitate, iar contributiile care le adauga nu se accepta. Cand vede alt tester pe magistrala, placa nu mai intreaba.

## VIN-ul tau este in jurnalele tale

De la V13.9, jurnalul de pe card si captura CAN incep cu masina: VIN, marca, model, an, motor, cutie (randul `CAR` din fisierul de evenimente, numit `MASINA` in V13.9, si marcajul `CAR` din captura). Raman pe cardul tau si pe PC-ul tau; nu se trimite nimic nicaieri. De la 3.7 aplicatia de PC arata VIN-ul in pagina ei, care se vede numai pe PC-ul tau.

- **Inainte sa dai cuiva un jurnal sau o captura, sterge randurile `CAR` (`MASINA` in V13.9) si marcajele `CAR`.**
- **Inainte sa publici o poza a paginii aplicatiei de PC, acopera VIN-ul.**
- Ca sa nu ajunga VIN-ul in jurnale, pune `DASH_LOG_VIN` pe `0` in `Dashboard_5B/Dashboard_5B.ino` si compileaza.

## Compilare

Nucleul Arduino si bibliotecile, exact in aceste versiuni (versiunea 2 a bibliotecilor de ecran si LVGL 9 nu se potrivesc). Sari peste prima linie daca ai deja o configuratie:

```powershell
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install "lvgl@8.4.0" "ESP32_Display_Panel@1.0.5" "ESP32_IO_Expander@1.1.1" "esp-lib-utils@0.2.3"
```

Tara canalelor Wi-Fi, fusul orar si ora de vara sunt puse pentru Romania in `Dashboard_5B/src/config.h` (`WIFI_COUNTRY`, `TIME_ZONE_HOURS`, `TIME_SUMMER_EU`); schimba-le daca stai in alta parte.

Apoi, in Windows, din acest folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\Dashboard_5B\build.ps1
powershell -ExecutionPolicy Bypass -File .\Dashboard_5B\build.ps1 -Port COM3
```

Prima comanda numai compileaza, a doua scrie si pe placa. LVGL isi cauta configuratia langa folderul lui, deci scriptul copiaza `lv_conf.h` in folderul `libraries`; daca acolo este alta, o pastreaza ca `lv_conf.h.bak`. Avertismentul "`esp_panel_board_custom_conf.h` file version is outdated" este normal.

In Arduino IDE, copiaza `lv_conf.h` cu mana si alege: placa `ESP32S3 Dev Module`, USB CDC On Boot `Enabled`, USB Mode `Hardware CDC and JTAG`, PSRAM `OPI PSRAM`, flash `16MB`, partitii `16M Flash (3MB APP/9.9MB FATFS)`, Arduino Runs On `Core 1`.

## Teste

Logica nu depinde de Arduino, deci se testeaza pe PC. Ai nevoie de Python 3 si `g++`:

```
python Dashboard_5B/tests/run_tests.py
python -m unittest discover -s pc_app/tests
```

A doua linie incearca aplicatia de PC si are nevoie de Windows.

## Aplicatia de PC

[pc_app](pc_app/README.ro.md) inregistreaza ce trimite placa, prin USB sau Wi-Fi, arata valorile live intr-o singura pagina, copiaza jurnalele de pe card, reda drumurile vechi si face rapoarte. Prin Wi-Fi propune si versiuni noi. Nu are nicio comanda spre masina. Ajung Windows si Python 3.12.

## Ce si unde

```text
Dashboard_5B/               sketch-ul Arduino, cu codul in engleza
|-- src/config.h            ce arata fiecare pagina, meniul, limitele: de aici incepi
|-- src/ui/                 paginile; numai desen
|-- src/*.h, src/*.cpp      logica: DPF, trip-uri, captura, ceas
|-- src/obd/                clientul OBD, pe bucati
|-- src/sd/                 jurnalul de pe card
|-- src/net/                Wi-Fi: legatura, cererile PC-ului, actualizarile
|-- src/ui_text_ro.h        textele in romana
|-- tests/                  teste pe PC
\-- fonts/                  fonturi, pictograme si generatoarele lor
docs/                       engleza si romana
pc_app/                     aplicatia de PC
```

## Contact

- Site: [www.heavy61.com](https://www.heavy61.com)
- E-mail: [mihai.popescu@heavy61.com](mailto:mihai.popescu@heavy61.com)

Pentru un defect sau o idee, deschide un issue. Nu trimite un VIN sau o captura bruta.

## Licenta

[MIT](LICENSE) pentru codul acestui proiect. Unele fisiere au licenta lor: vezi [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md).

Proiectul nu are legatura cu Skoda, Volkswagen, Bosch, Ross-Tech sau Waveshare. Numele spun numai cu ce functioneaza.
