# Siguranta

[English](../en/SAFETY.md) | [Cereri si formule](PARAMETRI.md)

## Placa numai citeste

| Cadru | Catre | De ce |
| --- | --- | --- |
| Modul `01` | `7DF` | valori standard |
| `22` | `7E0` | o lista fixa de identificatori |
| `10 03`, `3E 80`, `10 01` | `7E0` | deschide, tine si inchide sesiunea extinsa |
| confirmari de receptie | `7E0` | primeste raspunsurile lungi |

Nu trimite niciodata `10 02`, `11`, `14`, `27`, `28`, `2E`, `2F`, `31` sau `85`: nicio sesiune de programare, resetare, stergere de erori, acces de securitate, scriere, comanda de piese sau rutina. Nu incearca identificatori din afara listei. Un test din `Dashboard_5B/tests/test_obd_client.cpp` verifica fiecare cadru.

## Alt tester

Cand vede alt tester pe magistrala, placa tace. Cu VCDS foloseste pagina **Ascultare**, care nu trimite nimic.

## Legarea

- `CAN_H` la pinul 6, `CAN_L` la pinul 14, `GND` la pinul 4 sau 5. Verifica cu un aparat de masura inainte de legare.
- Terminatorul de 120 ohm al placii ramane **OFF**.
- Alimenteaza placa dintr-o sursa care se opreste odata cu contactul. Cererile ei pot tine treaza reteaua masinii si descarca bateria.
- **Niciodata + de la mufa OBD si cablul USB la un PC in acelasi timp.** Scoate firul + din `VIN` si izoleaza-l inainte sa bagi cablul USB, si scoate cablul USB inainte sa pui + la loc. Alimentata din 12 V, convertorul ei pune cei 5 V ai lui pe aceeasi linie cu mufa USB, deci poate impinge curent in portul PC-ului.

## La drum

- Nu este un instrument omologat. Viteza si avertizarile masinii au intaietate.
- Nu umbla la ecran in mers. PC-ul este treaba pasagerului.
- "Nu opri motorul" in timpul unei regenerari este un sfat, nu un motiv sa lasi masina pornita intr-un loc inchis sau pe iarba uscata: evacuarea trece de 600 C.
- Limitele si verdictul filtrului sunt orientative. Nu inlocuiesc un diagnostic.

## Datele tale

Capturile si jurnalele pot contine seria de sasiu, kilometrajul si ora drumurilor. Raman pe card si pe PC-ul tau. Nu le publica.

Wi-Fi este oprit pana il pornesti tu. Cu el, placa cere de pe internet numai ora (`pool.ntp.org`); valorile, jurnalele si versiunile noi merg direct intre placa si PC-ul tau, in reteaua ta. Nicio cerere din retea nu ajunge la masina: lista de cereri este inchisa si se gaseste in [RETEA](../../pc_app/docs/RETEA.md).

Parola Wi-Fi o scrii numai pe placa; nu apare in jurnale, in capturi sau in aplicatia de PC. Inainte sa dai placa altcuiva, apasa "Uita" langa fiecare retea si la "PC". Se poate uita numai o retea care se vede in clipa aceea; pentru celelalte, fa-o acolo unde se vad sau sterge toata memoria prin USB (`esptool erase-flash`) si incarca programul din nou. Mai multe in [SECURITY](../../SECURITY.md), in engleza.

## Versiuni noi prin Wi-Fi

O versiune se instaleaza numai dupa ce apesi "Instaleaza" pe placa, cu motorul oprit. Daca nu merge, placa revine singura la cea dinainte. Nu taia curentul cat se scrie; daca se intampla, porneste versiunea veche.
