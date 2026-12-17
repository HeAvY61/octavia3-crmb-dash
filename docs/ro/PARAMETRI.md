# Cereri si formule

English: [PARAMETERS.md](../en/PARAMETERS.md). Motoarele: 2.0 TDI CRMB (EA288), Bosch EDC17C64, MQB; si 1.6 TDI CXXB, care a mers o data, pe 17.12.2026.

Gateway-ul masinii nu trimite singur aceste valori. Placa intreaba, ECU-ul motorului raspunde. Ea intreaba pe `7DF` (Mode 01) sau pe `7E0` (celelalte); raspunsurile vin pe `7E8`, la 500 kbit/s. Calculatorul cutiei automate raspunde si el la cererile standard, pe `7E9`; placa foloseste numai faptul ca raspunde.

`A`, `B`, `C`... sunt octetii de date ai raspunsului. `u16` = 256 x A + B; `s16` este la fel, dar cu semn; `u32` are 4 octeti.

## Cat suntem de siguri

| Cuvant | Inteles |
| --- | --- |
| **confirmat** | raspunsul si intelesul lui au fost verificate pe o masina |
| **raspunde** | ECU-ul raspunde si valoarea este plauzibila, dar nu a fost comparata cu VCDS in acelasi moment |
| **neintrebat** | a raspuns intai alt identificator al aceleiasi valori |
| **refuzat** | acest ECU raspunde `7F 22 31`, si in sesiunea extinsa |
| **neincercat** | luat dintr-o lista, niciodata cerut pe o masina |

## Valori standard, Mode 01

| PID | Valoare | Formula | Unitate |
| --- | --- | --- | --- |
| `01` | numarul de erori memorate | A si 7F | |
| `04` | sarcina motorului | A x 100 / 255 | % |
| `05`, `0F` | apa, aer admisie | A - 40 | C |
| `0B` | presiune admisie, absoluta | A | kPa |
| `0C` | turatie | u16 / 4 | rpm |
| `0D` | viteza | A | km/h |
| `10` | debit de aer | u16 / 100 | g/s |
| `11`, `4C` | clapeta, masurata si ceruta | A x 100 / 255 | % |
| `1F` | timpul de la pornirea motorului | u16 | s |
| `21`, `31` | distanta cu martorul motor aprins; de la stergerea erorilor | u16 | km |
| `23` | presiunea din rampa | u16 / 10 | bar |
| `30` | incalziri de la stergerea erorilor | A | |
| `33` | presiunea de afara | A | kPa |
| `24` | lambda, senzorul 1, unde lipseste `34` (CXXB); anuntat, raspunsul nu a fost vazut inca | u16 x scara / 65535 | |
| `34`, `35` | lambda, senzorii 1 si 2 | u16 x scara / 65535; scara este octetul A din `4F`, de obicei 2 | |
| `42` | tensiunea la ECU | u16 / 1000 | V |
| `46` | aerul de afara | A - 40 | C |
| `49` | pedala de acceleratie | A x 100 / 255 | % |
| `62`, `63` | cuplu; cuplu de referinta | A - 125; u16 | %; Nm |
| `67` | lichid de racire, senzorul 2 | C - 40 | C |
| `69` | EGR, cerut si masurat | B, C x 100 / 255 | % |
| `77` | aerul dupa racitor, 2 senzori | B - 40, C - 40 | C |
| `78` | temperaturi de evacuare | senzorul 1: octetii B, C; senzorul 3: F, G; senzorul 4: H, I; fiecare u16 / 10 - 40 | C |
| `8B` | starea regenerarii | vezi `src/obd_extra.h`; **confirmat** la drum, cu o regenerare reala | |

Placa intreaba si ce PID-uri exista (`00`, `20`, `40`, `60`, `80`). CRMB nu anunta `2F` (nivel combustibil), `5C` (ulei), `7A` (presiune DPF) si `7C` (temperaturi DPF). Nici CXXB nu le anunta, si nici `34`, `62`, `63`, `69`; la `78` are senzorii 1, 2 si 3.

## Valorile filtrului de particule, serviciul 22

| Valoare | Identificator | Formula | Unitate | Pe CRMB | Pe CXXB | Sursa |
| --- | --- | --- | --- | --- | --- | --- |
| Funingine calculata | `114F` | u16 / 100 | g | raspunde | neintrebat | T6, WC, YG |
| | `2609`, `208B` | s16 / 100; u16 / 100 | g | refuzat | `2609` refuzat; **`208B` raspunde** | G7, T6 |
| Funingine masurata | `114E` | s16 / 100 | g | raspunde | neintrebat | G7 |
| | `1ABE`, `208C` | s16 / 100 | g | refuzat | `1ABE` refuzat; **`208C` raspunde** | G7, T6 |
| Cenusa | `178C` | u16 / 10 | g | raspunde | neintrebat | T6, WC |
| | `406C` | u16 / 100 | g | refuzat | **raspunde** | T6 |
| Distanta de la regenerare | `1156` | u32 / 1000 | km | raspunde | neintrebat | G7, YG |
| | `1ABA`, `208D` | u16 / 10 | km | refuzat | `1ABA` refuzat; **`208D` raspunde** | G7, T6 |
| Presiunea peste filtru | `14F5` | s16 minus offsetul citit cu motorul oprit | hPa | raspunde; creste cu turatia; scara de 1 hPa nu a fost inca comparata | refuzat | G7 |
| EGT 4 | `10F9` | u16 / 10 - 273,1 | C | raspunde; arata 0 C cu motorul oprit | mereu `7F 96`: fara senzor | G7, T6, WC |
| EGT 3 | `11B2` | u16 / 10 - 273,1 | C | folosit numai daca `78` nu da nimic | neintrebat | G7, T6, WC |
| Blocarea regenerarii | `1AC8` | A | | refuzat | refuzat | G7 |
| Temperatura uleiului | `11BE` | u16 / 10 - 273,1 | C | raspunde | refuzat | G7 |

Programul incearca identificatorii unei valori in ordinea din `CANDIDATES`, in `src/obd/tables.h`, si il pastreaza pe primul care raspunde.

## Cine este masina si celelalte calculatoare (V13.9)

Cereri numai de citire, fiecare mereu cu aceiasi octeti. Primele doua se trimit o data dupa ce raspunde motorul; fara raspuns se incearca de trei ori, apoi raman pana la pornirea urmatoare.

| Valoare | Cerere | Catre | Formula | Stare | Sursa |
| --- | --- | --- | --- | --- | --- |
| Codul motorului | `22 F1AD` | `7E0` | 4 litere | vazut raspunzand lui VCDS la CRMB; inca necerut de placa pe o masina | o captura de-a noastra |
| VIN | `09 02` | `7DF` | 17 caractere, descifrate pe placa: marca, model, an | vazut raspunzand lui VCDS la CRMB; inca necerut de placa pe o masina | SAE J1979 |
| Temperatura uleiului | `22 202F` | `714`, bord | A - 58 C; `FF` = fara valoare | **neincercat**: in nicio captura de-a noastra | G7, unde este trecut drept candidat, neverificat pe acea masina; TT |
| Treapta cutiei | `22 3816` | `7E1`, DQ200 | A - 2, sau A - 1 in alta lista; placa o pastreaza pe cea care se potriveste cu treapta calculata | **neincercat** | OB |
| Temperaturile ambreiajelor | `22 102B`, `22 102C` | `7E1`, DQ200 | A, in C | **neincercat**; numai in jurnal | OB |

Fiind neincercate, placa nu se increde in ele: treapta cutiei se arata numai dupa ce s-a potrivit cu treapta calculata din turatie si viteza, de mai multe ori si in cel putin doua trepte, iar R, N si P nu se arata deloc; uleiul se arata numai intre -40 si 170 C; fiecare raspuns brut este scris in jurnal. Uleiul se cere numai la motorul a carui fisa spune ca ECU-ul nu il da, iar cutia numai dupa ce a raspuns pe `7E9`.

## Surse

| Cod | Masina | Link |
| --- | --- | --- |
| G7 | Golf 7 GTD, cea mai apropiata: MQB, EA288 | https://github.com/SaulGoodman1337/Golf7_GTD_Torque_Custom_PIDS |
| T6 | VW T6 | https://www.t6forum.com/threads/vw-t6-custom-pid-codes-for-dpf.33964/ |
| WC | Audi A4 B8 2011 | https://github.com/meatpiHQ/wican-fw/issues/503 |
| YG | 2.0 TDI CAGA | https://github.com/yangosoft/dpf |
| DP | 1.4 TDI EA288; acolo `114F` cere sesiunea extinsa | https://github.com/Dvorinka/dashpi |
| TT | Audi TT, o propunere pentru lista OBDb: `FF` inseamna fara valoare; aici doar citita, nimic copiat | https://github.com/OBDb/Audi-TT/pull/47 |
| OB | listele OBDb pentru Skoda, Volkswagen, Audi A3 si Seat Leon; lista pentru Polo are A - 1 la treapta. Aici doar citite, nimic copiat | https://github.com/OBDb |

## Limitele din spatele culorilor

**Sunt pentru CRMB.** De la V13.9 placa le aplica numai cand a recunoscut acest motor; la CXXB si la un motor necunoscut valorile raman albe si nu se da niciun verdict. Pana la V13.8 se aplicau oricarui motor.

Vin dintr-un ghid pentru utilizatorii VCDS, nu de la Skoda sau Volkswagen. Numerele exacte sunt in `src/dpf_analysis.cpp`.

| Valoare | Normal | Atentie sau critic |
| --- | --- | --- |
| Funingine calculata | pana la 23-24 g, cand porneste o regenerare | de la 23 g, rosu de la 30 g; peste 40 g o regenerare inseamna risc de incendiu |
| Cenusa | 0-65 g | galben peste 65 g, rosu peste 80 g |
| Presiune, ralanti cald | 3-12 hPa | galben peste 12 hPa (pana la 850 rpm), rosu peste 25 hPa |
| Presiune, in sarcina | 50-150 hPa | galben peste 150 hPa, rosu peste 250 hPa |
| EGT 1, inainte de turbo | 400-650 C in sarcina | galben peste 800 C, rosu peste 850 C |
| EGT 3, inainte de DPF | 150-300 C; 580-650 C in regenerare | galben peste 650 C, rosu peste 750 C |
| EGT 4, dupa DPF | 130-280 C; 600-680 C in regenerare | galben peste 750 C, rosu peste 800 C |

## Verificarea unei valori cu VCDS

**Numai cu masina parcata.** Leaga VCDS si placa printr-un cablu OBD in Y si deschide **Ascultare** pe placa: ea nu trimite nimic si inregistreaza cererile lui VCDS. Arata in VCDS cate o singura valoare si noteaza trei citiri diferite. Doua citiri dau scara si offsetul, a treia le verifica. Scoate VIN-ul inainte sa publici ceva.
