# Ghidul capturii

Pornirea pe scurt este in [README.ro.md](../README.ro.md). Aici: legaturile, tastele, planul de test si raportul. Scopul capturilor cu VCDS: sa aflam ce cere VCDS, ce raspunde ECU-ul si unde sunt unghiul, treapta si valorile DPF.

## Siguranta

- **Soferul conduce, pasagerul lucreaza la PC.** Fara pasager, se lucreaza numai cu masina oprita.
- PC-ul sta **pe baterie**, nu pe incarcator.
- Placa primeste curent **numai din USB-ul PC-ului**. Cat timp cablul USB este pus, **nu se leaga 12 V** si nici acumulatorul placii: alimentata din 12 V, convertorul ei pune cei 5 V ai lui pe aceeasi linie cu mufa USB, deci poate impinge curent in portul PC-ului.
- Cablurile se prind, ca sa nu ajunga la pedale.
- Motorul pornit se tine numai afara sau cu usa garajului deschisa.
- Nu se face nimic din VCDS care scrie in masina: fara codari, adaptari, login, teste de actuatori sau regenerare fortata.

## 1. Legaturile (contactul oprit)

| Placa | Mufa OBD |
| --- | --- |
| CAN_H | pin 6 |
| CAN_L | pin 14 |
| GND | pin 4 sau 5 |
| USB | PC |

1. Comutatorul de **120 ohm de pe placa sta pe OFF**. Masina are deja rezistentele ei.
2. Pinul 16 al mufei (12 V) ramane **nelegat** cat timp placa este pe USB-ul PC-ului. Daca mufa ta are acest fir, scoate-l din `VIN` si izoleaza-l.
3. Pentru capturile cu VCDS, placa si VCDS trebuie legate in acelasi timp: e nevoie de un cablu OBD in Y, sau de alta cale de a ajunge la pinii 6, 14 si 4/5. Verifica intai pinii cu aparatul de masura.

## 2. Cand nu vin date

Pagina scrie motivul pe randul de sub titlu. Cadrele pierdute sunt in fila **Captura**; bine inseamna ca nu cresc. Daca placa mergea deja cand a venit PC-ul, un numar este acolo de la inceput: ce nu a citit nimeni pana atunci.

Cu `START.bat --console` ramane si fereastra neagra, cu un rand de stare si cu aceleasi taste. Exemplu bun: `0:01:20 cadre 4210 (52/s) | stricate 0 lipsa 0 | placa USB 0 SD 0 CAN 0 | trimise 0`

| Se vede | Ce faci |
| --- | --- |
| `astept placa (fara cablu; ...)` | Verifica cablul. Daca placa are alt port: `START.bat --port COM5` (portul din Manager dispozitive). Fara cablu, textul spune ce lipseste la Wi-Fi. |
| `PORT OCUPAT` | Inchide Serial Monitor sau alt program care foloseste placa. |
| Vine text, dar nu captura | Placa nu are V12.4 sau mai nou, ori captura este oprita in ea. |
| Nu vede cadre CAN | Contactul, firele CAN_H / CAN_L, comutatorul 120 ohm pe OFF. |
| `lipsa` sau `placa USB` cresc | Se pierd date spre PC. Continua; fisierul de pe card poate fi complet. |

Daca se scoate cablul, il pui la loc si captura continua in acelasi fisier. Placa reporneste, pentru ca USB este singura ei alimentare.

## 3. Tastele

| Tasta | Nota |
| --- | --- |
| `1`-`6`, `0` | treapta cuplata; 0 = punct mort |
| `p` / `o` | motor pornit / motor oprit |
| `v` | VCDS conectat |
| `s` / `b` | sesiune standard / sesiune Bosch |
| spatiu | marcaj simplu |
| `n` | scrii o nota si apesi Enter. Esc = renunti |
| `q` de doua ori | oprire, numai in fereastra neagra; altfel inchizi pagina |

Tastele merg in pagina, in filele **Live** si **Evenimente**, cat timp nu scrii intr-un camp. Fiecare scrie o nota si o confirma alaturi.
Ora notei este a apasarii tastei. Pentru o valoare scrie un cuvant si numarul: `unghi 12.1`. Foloseste **mereu acelasi cuvant** pentru acelasi lucru. Nota se poate scrie si in panou; ajunge singura in raport.

## 4. Ce stie panoul

- **Evenimente recunoscute singur:** motor pornit si oprit, regenerarea (inceput, durata, funinginea inainte si dupa), oprirea motorului in timpul ei, treptele, ECU care nu mai raspunde, alt tester, erori noi, date pierdute.
- **Trepte:** compara raportul masurat cu cel din program. Aici se vad treptele care nu au fost inca masurate.
- **Starea motorului:** ralanti, presiunea rampei, turbo, racire, ulei, incarcare, filtru, funingine. Numai masuratori, fara verdict; se compara intre drumuri asemanatoare.
- **Comparatia cu bordul:** scrii cifra de pe calculatorul masinii (consum mediu, instant, km, ulei), iar pagina arata valoarea noastra din acel moment si diferenta. Pentru mediu si km reseteaza calculatorul masinii si apasa in aceeasi clipa **Am resetat bordul acum**. Instantul se compara peste 20 km/h, cu media ultimelor 10 s; mediul, dupa cel putin 1 km. Merge si cu tasta `n`: `bord zero`, `bord mediu 5,8`, `bord instant 7,2`, `bord km 12,3`, `bord ulei 90`.
- **Pedala** arata 0 cand nu este apasata; ECU-ul trimite atunci 15%.
- Panoul numai citeste fisierul: daca se strica, captura merge mai departe si pagina se redeschide singura. Daca o inchizi tu, se opreste si captura. Pagina se vede numai de pe acest PC.

## 5. Planul de test

Modul placii se alege pe ecranul ei (Meniu > Ascultare). **Cand VCDS este legat, placa sta numai in ascultare (LISTEN).** Altfel doua aparate intreaba ECU-ul pe aceeasi adresa. In ascultare placa nu confirma cadrele, deci in masina oprita din contact poate sa nu se vada nimic.

**A. Proba, 2 minute, fara VCDS.** Contact pus. Verifica sa nu creasca `stricate` sau `lipsa`. Opreste, apoi dublu-click pe `extra\ANALYZE.bat`.

**B. VCDS, sesiune standard (LISTEN).**
1. Porneste captura, **apoi** VCDS. Apasa `v`.
2. Intra in 01 Motor, apasa `s`. Asteapta 30 s.
3. Deschide valorile masurate, pe rand: turatie, funingine, cenusa, temperaturi EGT. Inainte de fiecare grup scrie o nota: `n`, `grup funingine`.
4. Tine fiecare grup 30 s.

**C. VCDS, sesiune Bosch (LISTEN).** La fel ca B, dar alege sesiunea Bosch si apasa `b`. Opreste captura si fa fisier nou fata de B.

**D. Unghiul, masina pe loc (LISTEN).**
1. Afiseaza unghiul in VCDS.
2. Adu-l la o valoare si tine-l **nemiscat 3 secunde**. La mijlocul celor 3 secunde apasa `n`, scrie `unghi 12.1` si Enter.
3. Ia cel putin **8 valori**, mici si mari, si de ambele parti ale lui zero. **Nu le lua in ordine**: amesteca-le.

**E. Treptele, la drum (LISTEN).** Pasagerul apasa `1`-`6` dupa ce treapta este cuplata si ambreiajul ridicat de 2 secunde. Fiecare treapta de cel putin doua ori, in urcare si in coborare. Intre ele noteaza si `0`.

**F. Placa singura (NORMAL, VCDS scos).** Contactul oprit, scoate VCDS, apoi acelasi drum scurt numai cu placa, 10 minute.

## 6. Raportul

- **Dublu-click pe `extra\ANALYZE.bat`:** raportul ultimei capturi.
- **Un fisier tras peste el:** raportul lui. Merge si cu fisierul de pe cardul SD.
- **Comparatia:** selecteaza captura VCDS si captura placii si trage-le impreuna peste el. Windows poate schimba ordinea; raportul scrie sus care este A (VCDS) si care este B (placa). Daca sunt invers: `ANALYZE.bat compare vcds.log placa.log`.

Raportul se deschide in browser. Fisierele CSV de langa el se deschid in Excel: in romana cu `;` si virgula, in engleza cu `,` si punct.

In `mesaje.csv` si `valori_in_timp.csv`, ultima coloana, `binar`, arata in biti valorile de exact 2 octeti: `00 0F` = `00000000 00001111`. La celelalte lungimi ramane goala. Fisierul brut `.log` nu se schimba.

- Incepe cu primele randuri: daca sunt pierderi, o cerere care lipseste poate fi numai nevazuta.
- "Cautarea valorilor cunoscute" arata **candidati, nu dovezi**. Un candidat bun ramane primul si intr-o a doua captura.
- Sesiunea este dedusa din trafic. Daca placa a pornit dupa VCDS, apare "necunoscuta".

Pentru cazurile rare, din fereastra de comenzi deschisa in `pc_app\extra`:

    ANALYZE.bat report card.log --notes-from ..\captures\capture_usb.log    notele luate din captura USB facuta in acelasi timp
    ANALYZE.bat report fisier.log --notes puncte.csv                        note scrise de mana, randuri ca 10:15:30;unghi 12,1
    ANALYZE.bat correlate fisier.log --label unghi                          cauta numai cuvantul "unghi"
    ANALYZE.bat report fisier.log --lang en                                 raport in engleza, fara sa schimbe alegerea

Comenzile vechi (`raport`, `compara`, `coreleaza`, `--note`, `--note-din`, `--eticheta`) merg in continuare.

## 7. Date personale

Seed-ul si cheia de acces (serviciul 27) sunt ascunse in raport. **Fisierul brut `.log` le poate contine**, daca firmware-ul nu le mascheaza. Atat `.log`, cat si raportul pot contine seria de sasiu. Nu le publica.
