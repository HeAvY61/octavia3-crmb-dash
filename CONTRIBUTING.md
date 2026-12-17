# Contributing

Reports from other cars are welcome, with the CRMB, the CXXB or another engine of the family: the engine code, the gearbox, which identifiers answer, and the value VCDS shows at the same moment.

## Rules

1. **The board only reads.** On `7E0` only `22`, `10 03`, `3E 80`, `10 01` and flow control are allowed; see [SAFETY](docs/en/SAFETY.md). Changes that add `10 02`, `11`, `14`, `27`, `28`, `2E`, `2F`, `31` or `85` are refused.
2. A new value needs a source, or a capture that shows the request and the answer.
3. Logic goes in `src/`, without Arduino, with a test in `tests/`. Drawing goes in `src/ui/`.
4. The code of the sketch and its comments are in English; the PC application too. A text on the screen also needs its Romanian pair in `src/ui_text_ro.h`.

## Before a pull request

```
python Dashboard_5B/tests/run_tests.py
python -m unittest discover -s pc_app/tests
```

Say what you tried on the board and what on the car. "Not tried" is a good answer too.

## Private data

**Do not attach raw captures or VCDS reports.** They can contain the VIN, the mileage and the time of your drives. Copy only the lines that matter and replace the VIN. `.gitignore` keeps the usual capture files out, but check what you paste in an issue.
