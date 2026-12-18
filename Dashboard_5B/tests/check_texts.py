"""The two languages of the screen. Run from the sketch folder:

    python tests/check_texts.py          checks that every text has its Romanian pair
    python tests/check_texts.py --sort   also puts src/ui_text_ro.h in order

Every tr("...") and every TEXT("...") must be in the dictionary, and the dictionary must not
have pairs that nobody uses. The files of the board are English: no romanianText() outside the
screen, and the reason of the DPF verdict fits whole in its place in the log.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DICTIONARY = ROOT / 'src' / 'ui_text_ro.h'
STRING = r'"((?:[^"\\]|\\.)*)"'
PAIR = re.compile(r'^\{' + STRING + r', ' + STRING + r'\},$')


def key(line):
    return PAIR.match(line)[1].encode().decode('unicode_escape')


lines = DICTIONARY.read_text(encoding='utf-8').splitlines()
pairs = [line for line in lines if line.startswith('{')]
wrong = [line for line in pairs if not PAIR.match(line)]
if wrong:
    sys.exit('Not a pair: ' + '\n'.join(wrong))
if '--sort' in sys.argv:
    comments = [line for line in lines if line.startswith('//')]
    DICTIONARY.write_text('\n'.join(comments + sorted(set(pairs), key=key)) + '\n', encoding='utf-8', newline='\n')
known = {PAIR.match(line)[1] for line in pairs}

sources = [p for p in [*ROOT.glob('*.ino'), *(ROOT / 'src').rglob('*.h'), *(ROOT / 'src').rglob('*.cpp')]
           if p.name not in ('ui_text_ro.h', 'ui_text.h')]
used, literals = {}, set()
for path in sources:
    text = re.sub(r'^\s*//.*$', '', path.read_text(encoding='utf-8'), flags=re.M)
    text = re.sub(r'"\s*\n\s*"', '', text)  # a string written on several lines
    literals.update(re.findall(STRING, text))
    for found in re.finditer(r'\b(?:tr|TEXT|romanianText)\(\s*' + STRING, text):
        used.setdefault(found[1], path.name)
missing = {text: where for text, where in used.items() if text not in known}
idle = [text for text in sorted(known) if text not in literals]
for text, where in missing.items():
    print(f'without a pair, {where}: "{text}"')
for text in idle:
    print(f'nobody uses: "{text}"')
# A label that is already on a page is translated from what it shows, so each Romanian text leads back to one.
shared = {}
for line in pairs:
    shared.setdefault(PAIR.match(line)[2], []).append(PAIR.match(line)[1])
shared = {text: keys for text, keys in shared.items() if len(keys) > 1}
for text, keys in shared.items():
    print(f'the same in Romanian, "{text}": {keys}')
# V13.10: a file gets the text as it is in the code. romanianText() is for the screen only, inside tr().
roman = [p.name for p in sources if p.name != 'ui_text.cpp' and 'romanianText(' in p.read_text(encoding='utf-8')]
for name in roman:
    print(f'romanianText() outside the screen: {name}')
# The reason of the DPF verdict is written whole in the log.
room = int(re.search(r'char dpfReason\[(\d+)\]', (ROOT / 'src' / 'log_format.h').read_text(encoding='utf-8'))[1])
verdicts = re.sub(r'"\s*\n\s*"', '', (ROOT / 'src' / 'dpf_analysis.cpp').read_text(encoding='utf-8'))
long = [text for text in re.findall(STRING, verdicts) if len(text) >= room]
for text in long:
    print(f'does not fit in dpfReason[{room}]: "{text}"')
print(f'check_texts: {len(known)} pairs, {len(missing)} missing, {len(idle)} idle')
sys.exit(bool(missing or idle or shared or roman or long))
