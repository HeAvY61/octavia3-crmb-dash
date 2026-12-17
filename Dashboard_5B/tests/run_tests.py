"""Runs all PC tests. Needs Python 3 and g++ in PATH.

    python tests/run_tests.py            all of them
    python tests/run_tests.py obd_client one of them

The command that builds a test is written at the top of its file.
"""
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

SKETCH = pathlib.Path(__file__).resolve().parent.parent
COMMAND = re.compile(r'g\+\+ (.*?) -o ')


def run(command):
    result = subprocess.run(command, cwd=SKETCH, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        print(result.stdout.decode('utf-8', 'replace'))
    return result.returncode == 0


def main():
    if not shutil.which('g++'):
        sys.exit('g++ was not found. On Windows, w64devkit or MSYS2 have it.')
    files = sorted((SKETCH / 'tests').glob('test_*.cpp'))
    if len(sys.argv) > 1:
        files = [f for f in files if f.stem[len('test_'):] in sys.argv[1:]]
    if not files:
        sys.exit('No such test.')
    failed = []
    with tempfile.TemporaryDirectory() as folder:
        for file in files:
            options = []
            for option in COMMAND.search(file.read_text(encoding='utf-8'))[1].split():
                # There is no shell here to expand src/obd/*.cpp.
                options += sorted(p.relative_to(SKETCH).as_posix() for p in SKETCH.glob(option)) if '*' in option else [option]
            program = str(pathlib.Path(folder) / (file.stem + '.exe'))
            good = run(['g++', *options, '-o', program]) and run([program])
            print('ok    ' if good else 'FAILED', file.stem, flush=True)
            if not good:
                failed.append(file.stem)
    if len(sys.argv) == 1 and not run([sys.executable, 'tests/check_texts.py']):
        failed.append('check_texts')
    (SKETCH / 'shot_test.bmp').unlink(missing_ok=True)
    print(f'{len(files)} test programs, failed: {", ".join(failed) or "none"}')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
