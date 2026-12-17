# The board from the command line

For scripts and for an assistant (for example Claude) that prepares a version and sends it. The same things are done with buttons in the **Board** tab.

From `pc_app`:

    py -3 app\board.py status
    py -3 app\board.py logs                    copies what is new from the card; --raw also takes the raw CAN captures
    py -3 app\board.py send newest             sends the newest version from pc_app\firmware
    py -3 app\board.py send V13.7              or a certain one, or a .bin file

Only once, at the beginning:

    py -3 app\board.py find                    looks for the board; if it is not found: find 192.168.1.20
    py -3 app\board.py pair 123456             the code from the board: Connection, PC, Link

With `--json` every line is a JSON object. The key never appears.

| Exit code | Meaning |
| --- | --- |
| 0 | done |
| 1 | it did not work: a bad file, the disk |
| 3 | the board was not found |
| 4 | the board is not paired with this PC |
| 5 | the board refused; the word is in `error`, explained in [NETWORK_EN.md](NETWORK_EN.md) or below |

Words that come from the PC, not from the board: `api` the board speaks another version of this language; `refused` "Not now" was pressed; `no_answer` nobody pressed Install in 5 minutes; `cancelled` given up on the PC; `damaged` the version arrived damaged and the old one stayed; `went_back` the new version did not work and the old one is back; `not_back` the board did not answer after the restart.

## How a version is sent

1. Put the `.bin` file in `pc_app\firmware`.
2. `send` checks the file, announces it to the board and waits for at most 5 minutes.
3. **You press Install on the board's screen.** No command can skip this step.
4. The command ends with 0 only after the new version works. If it does not, the board goes back to the old one and the code is 5.
