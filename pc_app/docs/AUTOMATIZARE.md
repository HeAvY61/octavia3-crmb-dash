# Placa din linia de comanda

Pentru scripturi si pentru un asistent (de exemplu Claude) care pregateste o versiune si o trimite. Aceleasi lucruri se fac cu butoane in fila **Placa**.

Din `pc_app`:

    py -3 app\board.py status
    py -3 app\board.py logs                    ia de pe card ce este nou; --raw ia si capturile CAN brute
    py -3 app\board.py send newest             trimite cea mai noua versiune din pc_app\firmware
    py -3 app\board.py send V13.7              sau una anume, sau un fisier .bin

O singura data, la inceput:

    py -3 app\board.py find                    cauta placa; daca nu o gaseste: find 192.168.1.20
    py -3 app\board.py pair 123456             codul de pe placa: Conexiune, PC, Leaga

Cu `--json` fiecare rand este un obiect JSON. Cheia nu apare niciodata.

| Cod la iesire | Inseamna |
| --- | --- |
| 0 | gata |
| 1 | nu s-a reusit: fisier gresit, disc |
| 3 | placa nu este gasita |
| 4 | placa nu este legata de acest PC |
| 5 | placa a refuzat; cuvantul este in `error`, explicat in [RETEA.md](RETEA.md) sau mai jos |

Cuvintele care vin de la PC, nu de la placa: `api` placa vorbeste alta versiune a acestei limbi; `refused` s-a apasat "Nu acum"; `no_answer` nimeni nu a apasat Instaleaza in 5 minute; `cancelled` s-a renuntat de pe PC; `damaged` versiunea a ajuns stricata si a ramas cea veche; `went_back` versiunea noua nu a mers si a revenit cea veche; `not_back` placa nu a mai raspuns dupa repornire.

## Cum se trimite o versiune

1. Fisierul `.bin` se pune in `pc_app\firmware`.
2. `send` verifica fisierul, anunta placa si asteapta cel mult 5 minute.
3. **Tu apesi Instaleaza pe ecranul placii.** Nicio comanda nu poate trece peste acest pas.
4. Comanda se termina cu 0 numai dupa ce versiunea noua merge. Daca nu merge, placa revine la cea veche, iar codul este 5.
