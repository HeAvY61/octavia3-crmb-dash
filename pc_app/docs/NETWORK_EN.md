# The board in the network: language version 1

How the PC application talks to the board over Wi-Fi. The board answers, it never calls. Nothing here reaches the CAN bus: the board has no request that sends a frame. The Romanian version is [RETEA.md](RETEA.md).

## 1. Basics

- HTTP/1.1, port 80, only in the home network. The name is `octavia-dash.local`; the number shown on the board's "Connection" page works too.
- A request with data has the body `name=value;name=value`. Answers are JSON.
- A refusal has the code 400, 401, 403, 404, 409, 413 or 503 and the body `{"error":"word"}`. The words are listed in section 8.
- The board serves two long answers at once, one file and one live stream, plus short ones.

## 2. Requests

| Request | Signed | What it does |
| --- | --- | --- |
| `GET /v1/hello` | no | who is there: `name` (`octavia-dash`), `api` (1), `fw`, `board`, `boot`, `pairing`, `paired` |
| `POST /v1/pair` | no | `code=123456` -> `{"key":"64 hex digits"}` |
| `GET /v1/status` | yes | version, engine, signal, memory, CAN, card, live, clock; `crash`: a crash report is kept in the flash; `store`: the room for the networks, `left` must be 0 |
| `GET /v1/logs` | yes | the list of files on the card |
| `GET /v1/logs/<folder>/<name>?from=N` | yes | a file, from byte N |
| `POST /v1/logs/<folder>/<name>/copied` | yes | `bytes=N`: the PC has the whole file |
| `GET /v1/live` | yes | the records of the capture, as they come |
| `GET /v1/update` | yes | the state of an update |
| `POST /v1/update` | yes | announces a version, or `cancel=1` |
| `PUT /v1/update` | yes | the version itself |

Anything else gets 404.

## 3. Pairing

1. On the board the user opens "Connection" and presses "Link" on the PC card. A code of 6 digits appears, good for 2 minutes and 5 tries.
2. The PC sends the code and receives a key of 32 bytes, made by the board then.
3. The PC keeps the key in `pc_app/board.json`; the board keeps it in its own memory. The key is never shown, written in a log or sent again.

The board remembers one PC. A new pairing replaces the old one. "Forget" on the board deletes the key.

The key crosses the network once, unencrypted, during the pairing. Pair only in your own network.

## 4. Signature

Every signed request has two headers:

    X-Dash-Count: <count>
    X-Dash-Sign: <signature>

The signature is HMAC-SHA256 with the key, in small hex digits, over these five lines joined by `\n`, without one at the end: method, path with its query, `boot` from `/v1/hello`, count, SHA-256 of the body in small hex digits.

- `boot` is a random number, new at every start of the board.
- `count` (decimal) must be larger than the last one accepted since that start. The PC uses its clock in milliseconds, or the last count plus one.
- A wrong signature gets 401 `key`. A count that is too small gets 401 `count` with the last accepted one in `last`. After a restart the PC reads `boot` again.
- `PUT /v1/update` is signed with the SHA-256 announced before, so the board can refuse it before it reads the body.

A worked example, checked by the tests of both programs:

    key        000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f
    method     GET
    path       /v1/logs/LOG/20261216_115000.csv?from=4096
    boot       1234ABCD
    count      1765900000000
    digest     e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
    signature  d89991491eedfbfb2b7020a78cb79038bb6895cf2aa86ab47c13c01e2e536ca3

The signature protects against other devices in the network that want to ask something. It does not hide the contents.

## 5. Files

Each entry of the list has `name` (`LOG/...` or `SHOT/...`), `kind` (`log`, `events`, `shot`, `capture`), `bytes`, `busy` (being written now) and `copied`.

The body of a file is a row of blocks:

    [length: 4 bytes][data][CRC-32 of the data: 4 bytes]

Numbers are little endian; the CRC is the one from zip. A block has at most 65,536 bytes. Length 0 is the end and is followed by the number of bytes sent, on 4 bytes. Length `FFFFFFFF` means the card could not be read. An answer that stops without the end was cut.

The PC writes only checked blocks, into `<name>.<bytes>.part`. After an interruption it continues from the size of that file. The final name appears only when everything is there.

Files are read only while the engine is stopped. When it starts, the transfer stops.

`copied` is written on the card in `LOG/COPIED.TXT`, with the size. A file counts as copied only while its size stays the same. The PC never deletes anything on the board.

## 6. Live

The answer does not end. It has exactly the lines from [FORMAT_EN.md](FORMAT_EN.md), as on USB, starting with an `INFO` marker, without the board's plain texts. When the network is slow, identical frames become one `REPEAT` marker, as on the card; what still does not fit is counted in `STAT` as `net_drop`. A `STAT` comes every second, so silence means a broken link.

One PC at a time. The user can turn live off on the board: then the answer is 409 `off`.

## 7. Update

1. `POST /v1/update` with `version`, `board`, `bytes`, `sha256`. The board checks that the version is for it, that it fits and that the engine is stopped, then asks on its screen. The state is `offered`, for 5 minutes.
2. The user presses "Install": the state is `accepted`. Without that, the board takes nothing. "Not now" gives `refused`.
3. `PUT /v1/update` sends the file. The board keeps it in its memory and checks the SHA-256 and the version written inside; until here the flash is not touched. Then its state is `writing`: it turns its screen off, writes the file in the free place, next to the program that runs, and only then answers, after about half a minute. An answer that is lost means nothing: the state and the version after the restart say what happened.
4. The board restarts with the new version, on trial: the state is `trial`. If the screen, the CAN bus or the program itself does not work, it goes back by itself to the old version.

The version inside the file is the text `OCTAVIA3-DASH;board=<board>;version=<version>;`.

States: `none`, `offered`, `accepted`, `refused`, `receiving`, `writing`, `failed`, `trial`.

## 8. The words of a refusal

| Word | Meaning |
| --- | --- |
| `key`, `count` | the signature, see section 4 |
| `closed`, `code` | no pairing is open; wrong code |
| `engine` | the engine is running |
| `busy`, `file`, `size`, `card` | the file is being written; does not exist; has another size; the card cannot be read |
| `off` | live is turned off on the board |
| `board`, `large`, `confirm`, `damaged` | an update for another board; too large; not accepted on the screen; another SHA-256 |
| `taken` | another file, live stream or update is in progress |
| `unknown`, `request` | no such address; the request is not well written |
