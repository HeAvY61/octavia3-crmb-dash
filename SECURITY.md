# Security

## What counts as a security problem

- Anything that makes the board send a frame other than those in [SAFETY](docs/en/SAFETY.md).
- Anything that lets the PC application, or anybody in the same Wi-Fi network, reach the car.
- A version that gets on the board without "Install" touched on its screen, or that the board does not go back from when it does not work.
- A request that the board answers without the key made with the 6 digits, apart from `/v1/hello` (who it is) and the pairing itself.
- A Wi-Fi password or network name that leaves the board: in a log, a capture, over USB or over the network.
- Private data (VIN, places, names) that got into this repository.

## What is known

- What the PC and the board say to each other is not encrypted. The requests are signed, so nobody else can give them, but a person in the same Wi-Fi network could read the values, the logs and, in the minute of the pairing, the key. Pair the board at home, not in a public network.
- The Wi-Fi password is in the flash of the board without encryption. Whoever has the board in hand and a cable can read it.
- After a fall, the board keeps a copy of its state in the flash. It can contain the password, so do not attach it to an issue.

## How to report

Use **Security > Report a vulnerability** on the GitHub page of the project, so that it stays private. Do not put a VIN or a raw capture in a public issue.

Only the newest version gets fixes. This is a hobby project: there is no promised answer time.
