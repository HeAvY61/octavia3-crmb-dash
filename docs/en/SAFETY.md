# Safety

[Romana](../ro/SIGURANTA.md) | [Requests and formulas](PARAMETERS.md)

## The board only reads

| Frame | To | Why |
| --- | --- | --- |
| Mode `01` | `7DF` | standard values |
| `22` | `7E0` | a fixed list of identifiers |
| `10 03`, `3E 80`, `10 01` | `7E0` | opens, keeps and closes the extended session |
| flow control | `7E0` | receives long answers |
| `22 F1AD`, once | `7E0` | the engine code (V13.9) |
| `09 02`, once | `7DF` | the VIN (V13.9) |
| `22 202F` | `714`, the instrument cluster | the oil temperature, only on an engine that does not give it (V13.9) |
| `22 3816`, `22 102B`, `22 102C` | `7E1`, the automatic gearbox | the gear and the clutch temperatures, only when that gearbox answers (V13.9) |

Up to V13.8 the board talks only to the engine. V13.9 adds the last four rows: six frames, always the same bytes, written in one table (`Dashboard_5B/src/obd/modules.cpp`). The cluster and the gearbox get no session, no other service and no flow control. Their identifiers come from public lists and we have not seen them answered on a car; see [PARAMETERS](PARAMETERS.md#who-the-car-is-and-the-other-computers-v139). If you want a board that asks nothing outside the engine, stay on V13.8.

It never sends `10 02`, `11`, `14`, `27`, `28`, `2E`, `2F`, `31` or `85`: no programming session, reset, clearing of errors, security access, writing, control of parts or routines. It does not try identifiers that are not in the list. A test in `Dashboard_5B/tests/test_obd_client.cpp` checks every frame.

## Another tester

When the board sees another tester on the bus it becomes silent. With VCDS use the **Listening** page, which sends nothing at all.

## Connecting

- `CAN_H` to pin 6, `CAN_L` to pin 14, `GND` to pin 4 or 5. Check with a meter before you connect.
- The 120 ohm terminator of the board stays **OFF**.
- Power the board from a source that turns off with the ignition. Its requests can keep the network of the car awake and drain the battery.
- **Never the + of the OBD plug and the USB cable to a PC at the same time.** Take the + wire out of `VIN` and insulate it before you plug in the USB cable, and unplug the USB cable before you put the + back. Fed from 12 V, its converter puts its own 5 V on the same line as the USB socket, so it can push current into the port of the PC.

## On the road

- It is not a certified instrument. The speed and the warnings of the car come first.
- Do not touch the screen while driving. The PC is for the passenger.
- "Regeneration running - keep the engine on" is advice, never a reason to leave a car running in a closed space or over dry grass: the exhaust is above 600 C.
- The limits and the verdict of the DPF are a guide. They do not replace a diagnosis.

## Your data

Captures and logs can contain the VIN, the mileage and the time of the drives. They stay on the card and on your PC. Do not publish them.

From V13.9 on this is certain, not only possible: every log and every capture begins with the car and its VIN (the `CAR` row, called `MASINA` in V13.9, and the `CAR` marker). The VIN is never on the screen of the board or in a picture of it. From PC application 3.7 on it is shown in the page of the application, which is seen only on your PC: cover it before you publish a picture of that page. Delete those rows before you give a file to anybody, or build with `DASH_LOG_VIN 0`.

Wi-Fi is off until you turn it on. With it, the board asks the internet only for the time (`pool.ntp.org`); the values, the logs and the new versions go directly between the board and your PC, in your own network. No request from the network reaches the car: the list of requests is closed and is in [NETWORK](../../pc_app/docs/NETWORK_EN.md).

The Wi-Fi password is written only on the board, and is not in the logs, the captures or the PC application. Before you give the board to somebody, touch "Forget" beside each network, and at "PC". Only a network that is seen at that moment can be forgotten; for the others do it where they are seen, or erase the whole flash over USB (`esptool erase-flash`) and upload the program again. More in [SECURITY](../../SECURITY.md).

## New versions over Wi-Fi

A version is installed only after "Install" is touched on the board, with the engine stopped. If it does not work, the board goes back by itself to the one before. Do not cut the power while it is written; if it happens, the old version starts.
