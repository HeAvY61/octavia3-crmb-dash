# Octavia3 PC

Aplicatia de pe PC: inregistreaza ce trimite placa, prin cablu sau prin Wi-Fi, si arata valorile pe loc, intr-o singura pagina. Ia singura jurnalele de pe cardul placii si ii trimite versiuni noi. Spre masina nu trimite nimic. Nu are nevoie de internet.

## De unde pornesc

**Dublu-click pe `START.bat`.** Atat. Fereastra neagra apare o clipa si dispare; ramane numai pagina aplicatiei, iar captura merge in spatele ei.

**Cu cablu:** placa pe USB, Serial Monitor si Arduino IDE inchise, captura CAN pornita pe placa (firmware V12.4 sau mai nou). Portul este COM3; pentru altul: `START.bat --port COM5`.

> **Atentie:** inainte sa bagi cablul USB, desfa de la placa + (12 V) al mufei OBD si izoleaza firul. Cu amandoua legate, placa poate impinge curent in portul USB al PC-ului. Prin Wi-Fi, fara cablu, + poate ramane.

**Fara cablu:** placa si PC-ul in aceeasi retea Wi-Fi, placa legata o data din fila **Placa** (firmware V13.6 sau mai nou). Cand cablul lipseste, captura vine singura prin Wi-Fi.

**Oprirea:** inchide pagina din X. Se opresc si captura, si toate programele ei; ce s-a inregistrat este salvat. Daca vrei numai sa o dai la o parte, minimizeaz-o: captura merge mai departe.

**Browserul:** pagina se deschide in Edge, care vine cu Windows, ca o fereastra fara file. Daca lipseste, se foloseste Chrome, Brave, Vivaldi sau Chromium. Cu orice alt browser, de exemplu Firefox, pagina se deschide ca o fila obisnuita; cand o inchizi, totul se opreste dupa cateva secunde.

| Vreau sa... | Deschid |
| --- | --- |
| inregistrez si vad valorile | `START.bat` |
| fac raportul ultimei capturi | `extra\ANALYZE.bat` |
| fac raportul unui fisier, sau compar doua | trag fisierul sau fisierele peste `extra\ANALYZE.bat` |
| revad un drum vechi, ca si cum as merge acum | `extra\REPLAY.bat` (ultima captura cu date) sau trag un fisier peste el |
| redeschid numai panoul | `extra\PANEL.bat` |

## Unde sunt capturile

In `pc_app\captures`, cate un fisier `capture_AAAALLZZ_HHMMSS.log` pentru fiecare pornire. Se scriu pe loc, deci raman si daca se inchide fereastra. Langa ele stau notele scrise in panou (`_note.csv`) si rapoartele (`_raport`).

**Sunt date personale.** Fisierul `.log` si raportul pot contine seria de sasiu. Nu le publica.

## Ce face fiecare fila

| Fila | Ce arata |
| --- | --- |
| **Live** | toate cele 36 de valori, grupate (Mers, Temperaturi, Filtru DPF, Aer si injectie, ECU si baterie), 12 grafice, ultimele evenimente si campul pentru note |
| **Drum si motor** | distanta, consumul, treptele masurate (6 la cutia manuala, 7 la cea automata), comparatia cu bordul masinii, starea motorului |
| **Evenimente** | tot ce s-a intamplat, pe pagini: regenerari, porniri, trepte, note, erori |
| **Captura** | legatura cu placa, cadre pierdute, refuzuri de la ECU; de aici alegi o captura veche si apesi **Reda** |
| **Placa** | legatura prin Wi-Fi, jurnalele de pe card (si prin cablu), versiunea placii |

Totul incape fara derulare de la 1240 x 590 in sus, deci si pe 1366 x 768 si pe 1920 x 1080; intr-o fereastra mai mare cresc si literele, si butoanele. Randul de sub titlu este mereu acolo: spune de ce nu vin date (cablul, portul ocupat, reteaua), iar in regenerare se face rosu si spune sa nu opresti motorul.

- `--` inseamna ca valoarea nu a venit inca. O valoare stearsa (gri) este veche.
- Tine mouse-ul pe o valoare ca sa vezi de cand este.
- Consumul este estimat din aer si lambda, ca pe placa.

**La drum, la panou se uita numai pasagerul.**

## Placa prin Wi-Fi

Prima data:

1. Pe placa: de pe prima pagina trage spre dreapta, la **Conexiune**. Porneste Wi-Fi si alege aceeasi retea ca PC-ul.
2. In fila **Placa** apasa **Cauta placa**. Daca nu o gaseste, scrie adresa ei, din lista de dispozitive din pagina routerului.
3. Pe placa apasa **Leaga**, apoi scrie in aplicatie cele 6 cifre.
4. Pentru valorile live fara cablu, porneste **Valori live pe PC** din aceeasi pagina a placii.

Dupa aceea se gasesc singure.

- **Jurnalele** si pozele noi se copiaza singure in `pc_app\logs`, numai cu motorul oprit. Merge si prin cablu, fara Wi-Fi si fara legare, cu firmware V13.7 sau mai nou. PC-ul nu sterge nimic de pe card; placa sterge mai tarziu singura jurnalele mai vechi de 7 zile care au fost copiate. Capturile CAN brute, mari, se iau numai cu comanda din [docs/AUTOMATIZARE.md](docs/AUTOMATIZARE.md).
- **O versiune noua:** fisierul `.bin` sta in `pc_app\firmware`. Apesi **Trimite la placa**, apoi **Instaleaza** pe ecranul ei. Daca versiunea nu merge, placa revine singura la cea veche.
- **Masina recunoscuta** (firmware V13.9 sau mai nou): in tabelul capturii apar, pe randuri separate, marca, modelul si anul, seria de sasiu (VIN), codul motorului si cutia de viteze (de la PC 3.7). Cutia este un nume din fisa motorului, nu un cod citit din masina. Fila **Placa** si rapoartele arata masina intr-un singur rand, fara VIN. Pagina se vede numai pe acest PC. **O poza a paginii contine acum VIN-ul: acopera-l inainte sa o publici. Nu trimite fisiere de captura sau jurnale fara sa stergi randurile `CAR` (`MASINA` in V13.9) si marcajele `CAR`.**
- `board.json` tine cheia legarii. Nu il da nimanui; daca s-a pierdut, leaga placa din nou.
- **Uita placa** rupe legarea de pe PC. Cere inca o apasare in 4 secunde, deci o atingere din greseala nu schimba nimic.

## Redarea unui drum

Fiecare captura contine tot drumul, deci il poti revedea oricand, si fara placa. In fila **Captura** alegi captura si apesi **Reda**. Capturile facute cu placa pe birou sunt marcate „fara date de la masina”: in ele nu ai ce vedea. Sub titlu apare un rand galben:

- **Pauza / Reda** opreste si continua;
- bara muta la orice moment din drum. La capete scrie ora de inceput si de sfarsit, iar langa ea ora inregistrarii si viteza masinii, si cand tragi de bara;
- viteza: 1x (ca in realitate), 2x, 5x, 10x, 30x;
- **Inapoi la live** revine la captura de acum.

Valorile, graficele si evenimentele vin exact cand au venit atunci. Citeste si fisierul `CAN_....log` de pe cardul SD (incercat cu fisiere adevarate, din pagina Ascultare; inca nu si cu unul al unui drum intreg). Redarea numai citeste: fisierul vechi nu se schimba, iar o captura care merge in acest timp continua. Notele se scriu numai in captura live.

## Limba

Butoanele **RO | EN** din dreapta sus schimba pagina pe loc, iar alegerea se pastreaza. Rapoartele folosesc limba aleasa de la urmatoarea pornire.

## Mai departe

| Document | Contine |
| --- | --- |
| [docs/GHID.md](docs/GHID.md) | legaturile, tastele, notele, planul de test, raportul, ce faci cand ceva nu merge |
| [docs/CUM_FUNCTIONEAZA.md](docs/CUM_FUNCTIONEAZA.md) | partile programului, drumul datelor, testele |
| [docs/FORMAT.md](docs/FORMAT.md) | formatul fisierului de captura |
| [docs/RETEA.md](docs/RETEA.md) | limbajul dintre PC si placa, prin Wi-Fi |
| [docs/AUTOMATIZARE.md](docs/AUTOMATIZARE.md) | aceleasi lucruri din linia de comanda |

Este nevoie numai de Windows si Python 3.12 sau mai nou.

English: [README.md](README.md)
