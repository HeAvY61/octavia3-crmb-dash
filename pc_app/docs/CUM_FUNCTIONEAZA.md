# Cum functioneaza

Captura, panoul si raportul sunt trei programe mici care se leaga printr-un singur lucru: **fisierul capturii**. Captura il scrie, panoul si raportul il citesc.

```
 masina --CAN--> placa --USB sau--> capture.py -> captures\capture_....log
                         Wi-Fi  (numai asculta)          |
                                                         +--> panel.py ----> pagina live, pe acest PC
                                                         |        |
                                                         |        +--> capture_..._note.csv (notele din pagina)
                                                         |                     |
                                                         +--> analyze.py <-----+
                                                                  |
                                                                  +--> capture_..._raport\ (HTML si CSV)
```

De aici vin trei lucruri bune:

- un panou stricat nu opreste captura, pentru ca este alt program, nu atinge portul placii si are legatura lui prin Wi-Fi; captura il porneste din nou;
- o captura veche se vede la fel ca una noua;
- tot ce arata pagina se poate calcula din nou, oricand, din fisier.

## Pornirea si oprirea

`capture.py` porneste din nou, fara fereastra neagra, si aceasta se inchide. Apoi deschide panoul si ii spune, pe o legatura numai a lor (`live_page.py`), ce nu este in fisier: de ce asteapta placa, port ocupat, disc plin. Edge, Chrome si cele inrudite au un profil separat, deci procesul lor tine exact cat fereastra. In alt browser pagina este o fila: tine deschisa o legatura (`/alive`), care se rupe cand o inchizi; daca nu revine in 5 secunde, inseamna ca nu a fost doar reincarcata. Cand pagina este inchisa, panoul se termina, captura vede asta, scrie ultimul rand in fisier si se termina si ea. O eroare fara fereastra neagra apare intr-o fereastra mica.

## Drumul unei valori

1. **Portul** (`serial_port.py`). Deschide COM3. Nu poate scrie decat cele patru comenzi pentru fisierele de pe card, din [FORMAT.md](FORMAT.md), sectiunea 12; un test verifica asta. Liniile DTR si RTS raman oprite, ca placa sa nu reporneasca.
   Fara cablu, `network_port.py` ia aceleasi randuri prin Wi-Fi. De aici mai departe nu conteaza pe unde au venit.
2. **Inregistrarea** (`recorder.py`). Scrie octetii exact cum vin. Intre doua linii ale placii adauga liniile PC-ului: ora, notele, deconectarile. La 2 secunde cere discului sa salveze tot.
3. **Formatul** (`can_format.py`). Fiecare linie are numar de ordine, timp si suma de control. O linie stricata este numarata si sarita; un numar lipsa inseamna o pierdere.
4. **Mesajele** (`isotp.py`). Leaga mai multe cadre CAN intr-un raspuns intreg. Daca lipseste o bucata, mesajul se arunca, nu se ghiceste. Tot aici se sterg seed-ul si cheia de acces.
5. **Valorile** (`decode.py`). Formulele sunt aceleasi ca in programul placii.
6. **Evenimentele si calculele** (`live.py`, `engine_state.py`). Regenerare, porniri, trepte, distanta, consum, starea motorului.
7. **Pagina** (`follower.py`, `page_state.py`, `panel.py`, `web\`). Programul citeste ce s-a adaugat in fisier, iar pagina cere starea o data pe secunda.

**Redarea** (`playback.py`) trece o captura veche prin aceiasi pasi 3-7, dar citeste fisierul numai pana la momentul ales. Cand muti bara inapoi, reciteste de la inceput; dureaza cateva secunde la un drum lung. Fisierele de pe card nu au ora PC-ului, deci se ia ceasul placii.

**Placa prin Wi-Fi** (fila Placa). `board_link.py` tine legatura pe un fir al lui si face cate un lucru odata: cauta placa, ia jurnalele, trimite o versiune. Un jurnal sta cu terminatia `.part` pana este intreg si verificat, deci o copie rupta nu arata niciodata ca una buna. Limbajul este in [RETEA.md](RETEA.md).

**Jurnalele prin cablu** (`cable.py`). Cu o placa de la V13.7 incolo, aceleasi jurnale se copiaza si prin USB, langa captura. `recorder.py` le scoate randurile, deci fisierul capturii ramane ca inainte. Cat copiaza cablul, Wi-Fi lasa cardul in pace.

Raportul foloseste aceiasi pasi 3-6, plus perechile intrebare-raspuns (`uds.py`), de unde afla refuzurile, sesiunile si timpii.

## Fisierele

| Parte | Fisiere din `app\` |
| --- | --- |
| Captura | `capture.py` (pornirea), `live_page.py` (legatura cu panoul), `console.py` (fereastra neagra), `recorder.py`, `serial_port.py` |
| Panoul | `panel.py` (serverul), `follower.py` (urmareste fisierul), `playback.py` (reda o captura veche), `page_state.py` (ce primeste pagina), `window.py` (fereastra paginii, browserele, pornirea fara fereastra neagra), `web_files.py` |
| Pagina | `web\index.html`, `web\style.css`, `web\js\`: `main` (filele), `values`, `charts`, `events`, `tables`, `notes`, `playback`, `i18n`, `format`, `dom` |
| Placa prin Wi-Fi | `board_api.py` (cererile si semnatura), `board_find.py` (gasirea si `board.json`), `network_port.py` (live), `board_logs.py` (ce se copiaza, pe ambele cai), `cable.py` (prin USB), `board_update.py`, `board_link.py` (pentru pagina), `board.py` (linia de comanda), `web\js\board.js` |
| Calcule | `decode.py`, `live.py`, `engine_state.py` |
| Protocol | `can_format.py`, `isotp.py`, `uds.py`, `uds_names.py`, `capture_file.py` |
| Raportul | `analyze.py` (pornirea), `report.py`, `report_data.py`, `html_page.py`, `comparison.py`, `correlate.py` |
| Comune | `app_info.py` (versiunea si folderele), `i18n.py` si `web\lang\ro.json` (limba) |

Fara biblioteci de instalat: numai Python, HTML, CSS si JavaScript.

## De ce incape pagina fara derulare

Pagina are inaltimea ferestrei. Antetul, randul de anunt si grupele de valori au inaltime fixa; graficele iau ce ramane, iar lista de evenimente arata numai cate randuri incap. Restul evenimentelor sunt in fila lor, pe pagini. Panoul vechi avea toate partile una sub alta, cam 1900 de pixeli.

Ca sa adaugi o valoare: pune-o in `VALUES` si formula ei in `decode.py`, apoi locul ei in `GROUPS` din `web\js\values.js` si numele in romana in `ro.json`. Testele spun daca ai uitat ceva sau daca nu mai incape.

## Limba

Textele din cod sunt in engleza. `web\lang\ro.json` are perechea in romana pentru fiecare si este folosit si de Python, si de pagina. Alegerea sta in `settings.json`.

Cuvintele din fisierul capturii (`NOTE`, `CAPTURE`, `PORT open`) **nu se traduc**: tin de format. Pana la PC 3.2 erau in romana (`NOTA`, `CAPTURA`, `PORT deschis`), iar fisierele se numeau `captura_...`; capturile acelea se citesc la fel. Comparatia cu bordul intelege si `bord mediu 5,8`, si `dash average 5.8`.

## Siguranta datelor

- Serverul raspunde numai pe `127.0.0.1`. Verifica si numele cerut, iar scrierea unei note sau schimbarea limbii cer un antet pe care alta pagina web nu il poate trimite.
- Placa este cautata in retea numai dupa ce ceri tu, si numai la adrese din reteaua de acasa. Cheia sta in `board.json` si nu apare in pagina, in jurnale sau la linia de comanda.
- Pagina nu poate incarca nimic din afara; regula este trimisa browserului la fiecare raspuns.
- Textul din captura sau din note nu este niciodata executat: apare ca text, iar in CSV formulele sunt dezarmate.

## Testele

Ruleaza din `pc_app`, oricand: nu deschid portul placii.

    for %t in (tests\test_*.py) do py -3 %t

| Test | Ce verifica |
| --- | --- |
| `test_protocol.py` | formatul, exemplele din documentatie, mesajele, sesiunile, pierderile |
| `test_recorder.py` | portul, deconectarea, notele, tastele, un program intreg cu captura redata |
| `test_live.py` | formulele, evenimentele, treptele, consumul, starea motorului |
| `test_panel.py` | serverul, notele, limba, cererile venite din alta parte |
| `test_playback.py` | redarea: timpul, viteza, mutarea, fisierul de pe card, alegerea capturii |
| `test_board.py` | placa prin Wi-Fi, cu o placa inventata: semnatura, legarea, jurnale rupte la mijloc, live, versiuni stricate sau refuzate |
| `test_cable.py` | jurnalele prin cablu: randuri pierdute si stricate, motorul pornit, o placa veche |
| `test_board_firmware.py` | la fel, cu codul adevarat al placii, prin retea si printr-un cablu inventat |
| `test_board_link.py` | ce face fila Placa |
| `test_report.py` | raportul, comparatia, cautarea valorilor, ascunderea cheilor |
| `test_languages.py` | fiecare text are pereche, nimic dintr-o limba nu ramane in cealalta |
| `test_window.py` | cand este inchisa pagina, alte browsere, ce spune captura paginii, sfarsitul curat |
| `test_page.py` | cu Edge sau Chrome: fiecare fila, la sase marimi, in ambele limbi, cu toate valorile si texte lungi, fara derulare si fara text taiat; butoanele redarii, tastele |

Proba fara placa, cu o captura veche redata:

    START.bat --simulate captures\capture_....log --folder %TEMP%\proba

## Optiuni

| Program | Optiuni |
| --- | --- |
| `START.bat` | `--port COM5` sau `WIFI` (altfel cablul, apoi Wi-Fi), `--folder`, `--simulate`, `--seconds`, `--console` (ramane fereastra neagra), `--no-panel`, `--lang ro` sau `en` |
| `extra\PANEL.bat` | `--file`, `--play` (reda), `--folder`, `--port 8714` (adresa paginii), `--text` (numai evenimentele), `--no-browser`, `--console`, `--lang` |
| `extra\ANALYZE.bat` | `report`, `compare`, `correlate`; vezi [GHID.md](GHID.md) |

Numele vechi, in romana (`--dosar`, `--simulare`, `--durata`, `--fara-panou`, `--consola`), merg in continuare.
