# Formatul de captura CAN, versiunea 1

Pentru cine scrie firmware-ul V12.4. Acelasi format pe USB si pe cardul SD. Referinta: `can_format.py`; testele citesc chiar exemplele de mai jos.

"TREBUIE" = fara asta uneltele nu merg corect. "Recomandat" = alegerea ramane a autorului.

## 1. Linia

ASCII, o inregistrare pe linie, terminata cu `\n` (`\r\n` este acceptat). Se amesteca liber cu liniile de text obisnuite.

    $<corp>*<CRC>

- `$` urmat de `F,` sau `M,`. O linie de text obisnuita nu trebuie sa contina `$F,` sau `$M,`.
- `<CRC>`: 4 cifre hexa mari, CRC-16/CCITT-FALSE (polinom `1021`, start `FFFF`, fara reflectare, fara xor final), peste octetii dintre `$` si `*`, fara ele. Control: `123456789` da `29B1`.
- Numerele hexa: litere mari, fara `0x`, fara zerouri in fata (zero = `0`). Exceptie: ID-ul are latime fixa.
- Lungimea maxima: 64 de octeti pentru `F`, 258 pentru `M` (240 pana la V13.5), cu tot cu `\n`.
- O inregistrare TREBUIE scrisa intreaga, printr-un singur apel. Un `Serial.print` din alt task o poate rupe. CRC-ul arata ruptura, dar cadrul se pierde. Recomandat: si textul obisnuit trece prin acelasi task de scriere.
- Daca o linie de text ramane fara `\n`, inregistrarea lipita dupa ea se citeste totusi.

## 2. Cadru CAN

    $F,<seq>,<t>,<dir>,<id>,<dlc>,<date>*<CRC>

| Camp | Continut |
| --- | --- |
| `seq` | Numar de ordine pe 32 de biti, **comun** pentru `F` si `M`, +1 la fiecare inregistrare, de la 0 la pornirea placii. |
| `t` | Microsecunde de la pornire, pe **64 de biti** (`esp_timer_get_time()`). Nu se foloseste `micros()`: pe 32 de biti revine la zero dupa 71 de minute. |
| `dir` | `R` = primit de pe magistrala. `T` = trimis de placa, adica acceptat de driver (`twai_transmit` a intors `ESP_OK`). Pentru un cadru RTR se adauga `r`: `Rr`, `Tr`. |
| `id` | Standard: exact 3 cifre. Extins: exact 8 cifre. **Lungimea spune tipul.** |
| `dlc` | `0`-`8` |
| `date` | Exact `dlc` perechi hexa, fara spatii. Gol la `dlc` 0 si la RTR. `XX` = octet mascat (sectiunea 5). |

`seq` si `t` TREBUIE date impreuna, in aceeasi sectiune critica, **inainte** de impartirea spre USB si card. Astfel:

- `seq` si `t` cresc amandoua in ordinea din fisier;
- un cadru aruncat numai spre USB ramane pe card, cu acelasi numar;
- o gaura in `seq` inseamna pierdere pe acel drum.

Pentru `R`, `t` este momentul in care cadrul a fost scos din coada driverului, nu momentul de pe fir. Orice intarziere a taskului de receptie intra in latente. Pentru `T`, `t` se ia imediat dupa `twai_transmit`; cadrul pleaca pe fir putin mai tarziu. Cu `ss = 1` (o singura incercare, ca acum in `can_manager.cpp`) un cadru `T` poate sa nu ajunga pe fir. Daca driverul raporteaza esecul, se scrie marcajul `TXFAIL`.

## 3. Marcaje

    $M,<seq>,<t>,<NUME>,<cheie>=<valoare>;<cheie>=<valoare>*<CRC>

`NUME`: 1-16 caractere, `A-Z` si `_`. Cheile si valorile: numai `A-Z a-z 0-9 _ . : + -`. Cheile necunoscute se pastreaza, deci se pot adauga altele. Valorile numerice sunt **zecimale**, cu exceptia `boot`.

| Marcaj | Cand | Chei |
| --- | --- | --- |
| `START` | o data, prima inregistrare dupa pornirea placii (`seq` 0) | `fmt=1`, `fw`, `boot`, `reset` |
| `INFO` | la 5 s si la inceputul fiecarui fisier nou | `fmt`, `fw`, `boot`, `mode`, `rtc`, `rtc_ok` |
| `MODE` | la pornirea CAN si la fiecare schimbare | `mode=LISTEN` sau `NORMAL`, `bitrate=500000` |
| `RTC` | cand se seteaza ceasul | `rtc=2026-12-15T10:20:30`, `rtc_ok=1` sau `0` |
| `STAT` | la 1 s | `rx`, `tx`, `twai_lost`, `usb_drop`, `sd_drop`, `bus_err`, `usb_max`, `sd_max` |
| `TXFAIL` | cadru acceptat, dar netrimis | `id`, `n` |
| `CAR` | de la V13.9: dupa ce masina a fost recunoscuta, apoi dupa fiecare `INFO` | `vin`, `make`, `model`, `year`, `engine`, `engine_name`, `gearbox`, `gearbox_name`, `proof`, `limits`; lipsesc cele nestiute |

- `boot`: 8 cifre hexa aleatoare (`esp_random()`), aceleasi pana la urmatoarea pornire. Leaga fisierul USB de cel de pe card.
- `INFO` este obligatoriu pentru ca PC-ul se conecteaza de obicei dupa `START`.
- `CAR`: in valori, spatiul este scris `_`. `gearbox` este `manual`, `automatic` sau `unknown`; `proof` spune de unde se stie motorul: `code`, `lists`, `code+lists` sau `none`; `limits=1` cand placa are limite scrise pentru acest motor. **`vin` este seria de sasiu:** fisierul ramane pe PC, iar programele de aici nu o arata nicaieri. Lipseste cand placa a fost compilata cu `DASH_LOG_VIN 0`.
- `rtc`: ora locala, fara fus. `rtc_ok=1` numai daca ceasul este de incredere, cu aceeasi regula ca la stergerea jurnalelor.
- Contoarele `STAT` sunt **cumulate de la pornire**, nu pe secunda. `twai_lost` = cadre pierdute inainte sa primeasca `seq`: `rx_missed_count` + `rx_overrun_count` din `twai_get_status_info()`. Aceste pierderi **nu** lasa gaura in `seq`; se vad numai aici. `usb_drop` si `sd_drop` = inregistrari aruncate pe fiecare drum. `usb_max`, `sd_max` = umplerea maxima a bufferului, in procente.

## 4. Exemple de control

    $M,0,493E0,START,fmt=1;fw=V12.4;boot=3FA2910C;reset=POWERON*E228
    $M,1,7A120,MODE,mode=NORMAL;bitrate=500000*32D6
    $F,2,1E8480,T,7E0,8,0322F40C55555555*C1FE
    $F,3,1EAB90,R,7E8,8,0562F40C0C0A5555*CACB
    $F,4,1F0000,R,7E8,8,056703XXXXXXXXXX*4E78
    $F,5,1F1000,Rr,123,8,*25A7
    $F,6,1F2000,R,7DF,0,*5D4B
    $F,7,1F3000,R,17F00010,8,2010000000000000*A84C
    $M,8,2DC6C0,STAT,rx=5;tx=1;twai_lost=0;usb_drop=0;sd_drop=0;bus_err=0;usb_max=1;sd_max=1*6CEC
    $M,9,4C4B40,INFO,fmt=1;fw=V12.4;boot=3FA2910C;mode=NORMAL;rtc=2026-12-15T10:20:30;rtc_ok=1*4DC2

A cincea linie are cinci octeti mascati, a sasea este RTR, a saptea are `dlc` 0.

## 5. Seed si cheie

Regula proiectului: seed-ul si cheia nu ajung niciodata in jurnal. `analyze.py` le ascunde oricum, dar fisierul brut contine ce trimite placa. De aceea firmware-ul TREBUIE sa le mascheze cu `XX`, pentru fiecare pereche (ID, directie):

1. Cadru simplu (`0n`): daca octetul 2 este `27`, `67`, `29` sau `69`, se mascheaza octetii de la al patrulea inclusiv pana la sfarsit.
2. Primul cadru al unui mesaj lung (`1n nn`): daca octetul 3 este unul din cele patru, se mascheaza de la al cincilea inclusiv, si se marcheaza perechea.
3. Cadre `2n` pe o pereche marcata: se mascheaza tot, in afara de primul octet. Marcajul se sterge la urmatorul cadru `0n` sau `1n` pe aceeasi pereche.

CRC-ul se calculeaza dupa mascare.

## 6. Latimea de banda la 500 kbit/s

Fara biti de umplutura (cazul cel mai rapid), cu 3 biti de pauza intre cadre, `seq` de 7 cifre si `t` de 9 cifre:

| Cadre | Biti pe cadru | Cadre/s | Octeti pe linie | kB/s |
| --- | --- | --- | --- | --- |
| standard, 8 octeti | 111 | 4505 | 51 | 230 |
| extins, 8 octeti | 131 | 3817 | 56 | 214 |
| standard, 0 octeti | 47 | 10638 | 35 | **372** |

- Proiectare: **372 kB/s** teoretic, **230 kB/s** pentru magistrala plina cu cadre obisnuite de 8 octeti.
- La mufa OBD trece aproape numai diagnoza. Presupunand 500 cadre/s: 25 kB/s, adica circa 90 MB pe ora. La 230 kB/s ar fi 830 MB pe ora.
- USB full-speed (12 Mbit/s) are teoretic loc. Viteza reala a USB Serial/JTAG cu ecranul pornit **nu a fost masurata**. "115200" nu limiteaza nimic pe USB CDC.
- Cardul merge pe SPI si poate face pauze lungi la scriere. El este cel mai probabil punct slab. Se masoara pe placa.

## 7. Bufferul din firmware

Cozile tin inregistrari binare; textul se face abia la scriere.

    struct Rec { int64_t t; uint32_t seq; uint32_t id; uint8_t tip, dir, dlc, flags; uint8_t date[8]; };  // 32 octeti cu aliniere

Recomandat: **cate un inel pentru USB si pentru card, de 16384 de inregistrari = 512 KB fiecare, in PSRAM** (1 MB din 8 MB).

| Incarcare | Cat acopera un inel |
| --- | --- |
| 500 cadre/s (diagnoza) | 32 s |
| 4505 cadre/s | 3,6 s |
| 10638 cadre/s | 1,5 s |

Coada driverului TWAI, de 256 de cadre, acopera numai 57 ms la 4505 cadre/s si 24 ms la 10638. Acum se goleste din `loop()`, care asteapta uneori LVGL. Pentru captura TREBUIE un task separat de receptie, cu prioritate peste LVGL, care numai da `seq` si `t`, mascheaza si pune in inele.

Scrierea: bucati de 4-16 KB pe card, `flush` la cel mult 1 s. Fisier nou la fiecare pornire si la cel mult 512 MB. Numele recomandat: `CAN_aaaallzz_hhmmss.log`.

## 8. Cand nimeni nu citeste USB

**Se arunca si se numara; nu se asteapta niciodata.**

1. Receptia nu scrie direct pe USB sau pe card si nu asteapta loc in inel (timp de asteptare 0).
2. Inel plin: se arunca inregistrarea **noua**, se creste `usb_drop` sau `sd_drop`. Celalalt drum nu este afectat.
3. Taskul USB scrie o linie numai daca `Serial.availableForWrite()` arata loc pentru ea intreaga. Altfel cedeaza timpul si incearca din nou.
4. De verificat pe placa: cat sta `Serial.write()` cand cablul e conectat, dar portul e inchis, si efectul lui `Serial.setTxTimeoutMs(0)`. Cu timpul 0 o linie poate pleca numai in parte; CRC-ul o prinde, dar se numara la `usb_drop`.
5. Fara PC inelul USB se umple. Recomandat: dupa 2 s fara progres se goleste inelul, se aduna la `usb_drop` si se continua cu date proaspete. Altfel, la conectare vin intai zeci de secunde vechi.
6. Placa nu asteapta DTR: uneltele tin DTR si RTS oprite, ca sa nu o reseteze.
7. Captura nu schimba ce trimite placa pe CAN. In modul `LISTEN` nu se trimite nimic, nici ACK.

## 9. Codul de scriere

Compilat si comparat cu `can_format.py` de teste.

```c
#include <stdint.h>
#include <stdio.h>

static uint16_t can_crc16(const char *p, size_t n) {
    uint16_t c = 0xFFFF;
    while (n--) {
        c ^= (uint16_t)((uint8_t)*p++) << 8;
        for (int i = 0; i < 8; i++) c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
    }
    return c;
}

/* mask: bitul i = 1 -> octetul i se scrie XX. Intoarce lungimea liniei; out are cel putin 72 de octeti. */
static int can_line(char *out, uint32_t seq, uint64_t t_us, char dir, int rtr,
                    uint32_t id, int ext, uint8_t dlc, const uint8_t *data, uint8_t mask) {
    static const char H[] = "0123456789ABCDEF";
    char t[17];
    int k = 16, n;
    if (dlc > 8) dlc = 8;
    t[16] = 0;
    do { t[--k] = H[t_us & 15]; t_us >>= 4; } while (t_us);   /* fara %llX, care poate lipsi din newlib nano */
    n = sprintf(out, ext ? "$F,%lX,%s,%c%s,%08lX,%u," : "$F,%lX,%s,%c%s,%03lX,%u,",
                (unsigned long)seq, t + k, dir, rtr ? "r" : "", (unsigned long)id, (unsigned)dlc);
    for (int i = 0; i < dlc && !rtr; i++) {
        out[n++] = (mask >> i & 1) ? 'X' : H[data[i] >> 4];
        out[n++] = (mask >> i & 1) ? 'X' : H[data[i] & 15];
    }
    n += sprintf(out + n, "*%04X\n", (unsigned)can_crc16(out + 1, (size_t)(n - 1)));
    return n;
}
```

## 10. Liniile scrise de PC

`capture.py` pastreaza octetii placii neschimbati si adauga linii proprii, numai intre doua linii:

    #PC,2026-12-15T10:20:30.123,<TIP>,<text>

| Tip | Rol |
| --- | --- |
| `CAPTURE`, `STOP` | inceputul si sfarsitul |
| `PORT` | `open` (deschis) / `lost: <motivul>` (pierdut) |
| `NOTE` | nota operatorului, cu ora apasarii tastei |
| `SYNC` | `t=<hexa>`: ultimul `t` citit, pentru legatura dintre ceasul placii si al PC-ului |

Pana la PC 3.2 cuvintele erau `CAPTURA`, `NOTA`, `deschis` si `pierdut`; programele le citesc in continuare.

Firmware-ul TREBUIE sa nu scrie linii care incep cu `#PC,`.

## 11. Cadre identice adunate (V12.6)

Numai pe card si, din V13.6, prin Wi-Fi, si numai cand drumul nu tine pasul. Pe USB se scrie mai departe fiecare cadru.

Cand bufferul cardului sau al retelei este plin cel putin pe jumatate, cadrele identice cu cel scris chiar inainte (acelasi `id`, `dir`, `dlc` si aceleasi date, fara octeti mascati) nu se mai scriu unul cate unul. Se numara si se scrie un singur marcaj:

    $M,<seq>,<t>,REPEAT,n=<cate>;from=<seq primul>*<CRC>

- `n`: cate cadre lipsesc din fisier. Toate sunt identice cu inregistrarea `F` aflata imediat inaintea marcajului.
- `from`: `seq` al primului cadru lipsa, **zecimal**. Urmeaza chiar dupa cadrul `F` dinainte.
- `seq` si `t` ale marcajului sunt ale **ultimului** cadru lipsa. Marcajul nu consuma un numar nou, deci `n = seq - from + 1`. Din cele doua `t` se afla si ritmul cadrelor.
- Orice alta inregistrare, de exemplu `STAT` la fiecare secunda, inchide numaratoarea.
- `STAT` are in plus cheia `sd_rep`: cate cadre au fost adunate asa pe card, de la pornire. Pentru retea: `net_rep` si `net_drop` (V13.6).
- Ce nu incape in buffer, inclusiv un marcaj `REPEAT` cu cadrele lui, se numara la `sd_drop`, ca inainte.

Octavia3 PC 3.0 cunoaste marcajul: cadrele adunate se numara ca primite, nu ca lipsa. Versiunea 2.0 raporta `n - 1` inregistrari lipsa pentru fiecare `REPEAT`.

## 12. Fisierele de pe card, prin cablu (V13.7)

Singurul lucru pe care PC-ul il scrie placii prin USB. Cate o comanda pe rand, incheiata cu `\n`; `tag` sunt doua cifre hexazecimale alese de PC, iar raspunsul le poarta inapoi.

| Comanda | Ce cere |
| --- | --- |
| `LIST <tag>` | fisierele, ca acelasi JSON ca la `GET /v1/logs` din [RETEA.md](RETEA.md) |
| `READ <tag> <folder>/<nume> <de la>` | un fisier, de la acest octet incolo |
| `DONE <tag> <folder>/<nume> <octeti>` | PC-ul are fisierul intreg |
| `STOP` | nu mai trimite |

Orice alt rand este ignorat. Niciuna nu ajunge la masina. Raspunsul:

    $L,<tag>,<offset>,<base64>*<CRC>
    $L,<tag>,END,<octeti>*<CRC>
    $L,<tag>,NO,<cuvant>*<CRC>

- CRC-ul este cel din sectiunea 1. `offset` si `octeti` sunt zecimale; un rand duce cel mult 177 de octeti din fisier.
- `<cuvant>`: `engine` (motorul merge), `card`, `file`, `busy`, `size`, `taken` (reteaua citeste acum cardul).
- Randurile acestea nu au `seq` si nu fac parte din captura: Octavia3 PC le scoate si scrie restul in fisier. Ele iau numai locul pe care il lasa captura.
- Dupa un rand pierdut sau stricat, PC-ul trimite `STOP`, apoi din nou `READ` de la ultimul octet bun.
