# Log names: old and new

Up to V13.9 the board wrote Romanian names into its files: the columns of the log, the types and the texts of the events. From V13.10 on everything it writes is English. The numbers, the order of the columns and the units did not change.

| File | What it does |
| --- | --- |
| `log_names.py` | the table old - new. `python log_names.py` prints it as Markdown; `python log_names.py pairs` prints `old<TAB>new`, the longest first |
| `convert.py` | rewrites a log of V13.9 or older with the new names |
| `test_log_names.py` | `python -B test_log_names.py` |

## An old log with the new names

```
python convert.py LOG/20261215_081502.csv
python convert.py LOG/20261215_081502_EV.csv
```

- The new file is written beside the old one, with `_en` before `.csv`. The old file is not changed, and an existing file is never overwritten.
- It works on both kinds of files: the values and the events (`_EV`). The CAN capture needs nothing: it was English already.
- The reason of the DPF verdict and how a regeneration ended were the Romanian texts of the screen. They are put back in English with the dictionary of the program, `src/ui_text_ro.h`, found by itself; `--texts <file>` names another one.
- Up to V13.9 the reason was cut at 63 characters. Where the beginning fits only one reason, the whole reason is written.
- A text the table does not know stays as it is. Tried on all our logs from the card, 63 files made by versions up to V13.8: no Romanian name was left.

Python 3.10 or newer, nothing to install.

Romana: tabelul numelor vechi si noi din jurnale si un program care rescrie un jurnal vechi cu numele noi, langa cel vechi. Numerele nu sunt atinse.
