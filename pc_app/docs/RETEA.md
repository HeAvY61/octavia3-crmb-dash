# Placa in retea: limbajul, versiunea 1

Cum vorbeste aplicatia de PC cu placa prin Wi-Fi. Placa raspunde, nu cheama niciodata. Nimic de aici nu ajunge pe magistrala CAN: placa nu are nicio cerere care sa trimita un cadru. Varianta in engleza este [NETWORK_EN.md](NETWORK_EN.md).

## 1. De baza

- HTTP/1.1, portul 80, numai in reteaua de acasa. Numele este `octavia-dash.local`; merge si numarul aratat pe pagina "Conexiune" a placii.
- O cerere cu date are corpul `nume=valoare;nume=valoare`. Raspunsurile sunt JSON.
- Un refuz are codul 400, 401, 403, 404, 409, 413 sau 503 si corpul `{"error":"cuvant"}`. Cuvintele sunt in sectiunea 8.
- Placa serveste odata doua raspunsuri lungi, un fisier si un flux live, plus cele scurte.

## 2. Cererile

| Cererea | Semnata | Ce face |
| --- | --- | --- |
| `GET /v1/hello` | nu | cine este acolo: `name` (`octavia-dash`), `api` (1), `fw`, `board`, `boot`, `pairing`, `paired` |
| `POST /v1/pair` | nu | `code=123456` -> `{"key":"64 de cifre hexa"}` |
| `GET /v1/status` | da | versiunea, motorul, semnalul, memoria, CAN, cardul, live, ceasul; `crash`: in memorie este raportul unei caderi; `store`: locurile retelelor, `left` trebuie sa fie 0 |
| `GET /v1/logs` | da | lista fisierelor de pe card |
| `GET /v1/logs/<folder>/<nume>?from=N` | da | un fisier, de la octetul N |
| `POST /v1/logs/<folder>/<nume>/copied` | da | `bytes=N`: PC-ul are tot fisierul |
| `GET /v1/live` | da | inregistrarile capturii, pe masura ce vin |
| `GET /v1/update` | da | starea unei actualizari |
| `POST /v1/update` | da | anunta o versiune, sau `cancel=1` |
| `PUT /v1/update` | da | versiunea insasi |

Orice altceva primeste 404.

## 3. Legarea

1. Pe placa deschizi "Conexiune" si apesi "Leaga" pe cardul PC. Apare un cod de 6 cifre, bun 2 minute si 5 incercari.
2. PC-ul trimite codul si primeste o cheie de 32 de octeti, facuta atunci de placa.
3. PC-ul tine cheia in `pc_app/board.json`; placa o tine in memoria ei. Cheia nu se arata, nu se scrie in jurnale si nu se mai trimite.

Placa tine minte un singur PC. O legare noua il inlocuieste pe cel vechi. "Uita" pe placa sterge cheia.

Cheia trece prin retea o singura data, necriptata, la legare. Leaga placa numai in reteaua ta.

## 4. Semnatura

Fiecare cerere semnata are doua anteturi:

    X-Dash-Count: <numarator>
    X-Dash-Sign: <semnatura>

Semnatura este HMAC-SHA256 cu cheia, in cifre hexa mici, peste aceste cinci randuri legate prin `\n`, fara unul la sfarsit: metoda, calea cu tot cu intrebare, `boot` din `/v1/hello`, numaratorul, SHA-256 al corpului in cifre hexa mici.

- `boot` este un numar la intamplare, altul la fiecare pornire a placii.
- Numaratorul (zecimal) trebuie sa fie mai mare decat ultimul primit de la acea pornire. PC-ul foloseste ceasul lui in milisecunde, sau ultimul plus unu.
- O semnatura gresita primeste 401 `key`. Un numarator prea mic primeste 401 `count`, cu ultimul primit in `last`. Dupa o repornire, PC-ul citeste din nou `boot`.
- `PUT /v1/update` se semneaza cu SHA-256 anuntat inainte, deci placa il poate refuza inainte sa citeasca corpul.

Un exemplu lucrat, verificat de testele ambelor programe:

    key        000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f
    method     GET
    path       /v1/logs/LOG/20261216_115000.csv?from=4096
    boot       1234ABCD
    count      1765900000000
    digest     e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
    signature  d89991491eedfbfb2b7020a78cb79038bb6895cf2aa86ab47c13c01e2e536ca3

Semnatura apara de alte aparate din retea care ar vrea sa ceara ceva. Nu ascunde continutul.

## 5. Fisierele

Fiecare rand din lista are `name` (`LOG/...` sau `SHOT/...`), `kind` (`log`, `events`, `shot`, `capture`), `bytes`, `busy` (se scrie acum) si `copied`.

Corpul unui fisier este un sir de blocuri:

    [lungimea: 4 octeti][datele][CRC-32 al datelor: 4 octeti]

Numerele sunt little endian; CRC-ul este cel din zip. Un bloc are cel mult 65.536 de octeti. Lungimea 0 este sfarsitul si este urmata de numarul de octeti trimisi, pe 4 octeti. Lungimea `FFFFFFFF` inseamna ca nu s-a putut citi cardul. Un raspuns care se opreste fara sfarsit a fost taiat.

PC-ul scrie numai blocurile verificate, in `<nume>.<octeti>.part`. Dupa o intrerupere continua de la marimea acelui fisier. Numele adevarat apare numai cand este tot.

Fisierele se citesc numai cu motorul oprit. Daca porneste, transferul se opreste.

`copied` se scrie pe card, in `LOG/COPIED.TXT`, cu marimea. Un fisier este socotit copiat numai cat timp are aceeasi marime. PC-ul nu sterge niciodata nimic de pe placa.

## 6. Live

Raspunsul nu se termina. Are exact randurile din [FORMAT.md](FORMAT.md), ca pe USB, incepand cu un marcaj `INFO`, fara textele simple ale placii. Cand reteaua este inceata, cadrele identice devin un singur marcaj `REPEAT`, ca pe card; ce tot nu incape se numara in `STAT` la `net_drop`. Un `STAT` vine in fiecare secunda, deci linistea inseamna legatura rupta.

Cate un PC odata. Live se poate opri de pe placa: atunci raspunsul este 409 `off`.

## 7. Actualizarea

1. `POST /v1/update` cu `version`, `board`, `bytes`, `sha256`. Placa verifica daca versiunea este pentru ea, daca incape si daca motorul este oprit, apoi intreaba pe ecran. Starea este `offered`, 5 minute.
2. Apesi "Instaleaza": starea este `accepted`. Fara asta placa nu primeste nimic. "Nu acum" da `refused`.
3. `PUT /v1/update` trimite fisierul. Placa il tine in memorie si verifica SHA-256 si versiunea scrisa inauntru; pana aici nu scrie nimic in flash. Apoi starea ei este `writing`: stinge ecranul, scrie fisierul in locul liber, langa programul care merge, si abia apoi raspunde, dupa circa o jumatate de minut. Un raspuns pierdut nu inseamna nimic: starea si versiunea de dupa repornire spun ce s-a intamplat.
4. Placa reporneste cu versiunea noua, de proba: starea este `trial`. Daca ecranul, magistrala CAN sau programul nu merg, revine singura la versiunea veche.

Versiunea din fisier este textul `OCTAVIA3-DASH;board=<placa>;version=<versiunea>;`.

Stari: `none`, `offered`, `accepted`, `refused`, `receiving`, `writing`, `failed`, `trial`.

## 8. Cuvintele unui refuz

| Cuvantul | Inseamna |
| --- | --- |
| `key`, `count` | semnatura, vezi sectiunea 4 |
| `closed`, `code` | legarea nu este deschisa; cod gresit |
| `engine` | motorul merge |
| `busy`, `file`, `size`, `card` | fisierul se scrie acum; nu exista; are alta marime; nu se poate citi cardul |
| `off` | live este oprit pe placa |
| `board`, `large`, `confirm`, `damaged` | versiune pentru alta placa; prea mare; neacceptata pe ecran; alt SHA-256 |
| `taken` | este in curs alt fisier, alt live sau o actualizare |
| `unknown`, `request` | nu exista adresa; cererea nu este scrisa bine |
