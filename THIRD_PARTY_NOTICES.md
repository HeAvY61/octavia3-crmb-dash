# Third-party notices

The [MIT licence](LICENSE) covers the code written for this project. These files come from others:

| Files in `Dashboard_5B/` | From | Licence |
| --- | --- | --- |
| `src/lvgl_v8_port.h`, `src/lvgl_v8_port.cpp` (changed) | Espressif, examples of ESP32_Display_Panel | CC0-1.0 |
| `esp_panel_board_custom_conf.h` (changed for this board) | Espressif, ESP32_Display_Panel | [Apache-2.0](licenses/Apache-2.0.txt) |
| `lv_conf.h` (changed) | LVGL 8.4, configuration template | [MIT, LVGL Kft](licenses/LVGL-MIT.txt) |
| `fonts/montserrat_*.h` | [Montserrat](https://github.com/JulietaUla/Montserrat), The Montserrat Project Authors; digits and a few letters, converted for LVGL | [SIL OFL 1.1](licenses/OFL-1.1.txt) |

The icons in `fonts/ui_icons.h` were drawn for this project by `fonts/generate_ui_assets.py`.

The libraries are not in this repository; the commands in the README download them: LVGL (MIT), ESP32_Display_Panel, ESP32_IO_Expander and esp-lib-utils (Apache-2.0), Arduino core for ESP32 (LGPL-2.1).

## Origin

The project started from a demo sketch, `Speedo_demo.zip`, offered in the description of [this YouTube video](https://www.youtube.com/watch?v=h2JC2m5xeXU&t=449s). Thank you to its author. No licence was found with the demo, so the files that still had lines from it, the gauge and its helper, were removed and written again in V13.4. If you are the author and want a different mention, open an issue.

The lists of identifiers for the DPF values are credited in [docs/en/PARAMETERS.md](docs/en/PARAMETERS.md).
