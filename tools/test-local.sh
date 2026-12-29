#!/usr/bin/env bash
# Run the emulation tests against the last build (tools/build-local.sh), 3 at a time, the
# longest first, in low priority.
#   tools/test-local.sh             all
#   tools/test-local.sh vfo scan    those whose name holds one of the words
# A test that lasts over 5 minutes is stopped and counted as failed. The end of the output of
# each failed test is shown; the exit code is 0 only if every test ran and passed.
set -euo pipefail
cd "$(dirname "$0")/.."
# The toolchain of this machine, whatever the caller's PATH.
for dir in ~/falcon-toolchain/venv/bin ~/falcon-toolchain/gcc/bin; do
    [ -d "$dir" ] && PATH="$dir:$PATH"
done
export PATH
command -v arm-none-eabi-gcc >/dev/null || { echo "arm-none-eabi-gcc not found" >&2; exit 2; }
python3 -c 'import unicorn, elftools' || { echo "see tools/requirements-tests.txt" >&2; exit 2; }
exec nice -n 10 python3 - "$@" <<'PY'
import os, signal, subprocess, sys, tempfile, time
from concurrent.futures import ThreadPoolExecutor, as_completed
from pathlib import Path

LIMIT, JOBS = 300, 3
LONG = ['test_installer', 'test_aprs_arm', 'test_spectrum_app_arm', 'test_app_pool_arm', 'test_slots_tool_arm',
        'test_scanner_arm', 'test_vfo_scan_arm', 'test_pager_arm', 'test_fguide_arm', 'test_zoom_arm']
tests = sorted([*Path('sources/runtime/tools/tests').glob('test_*.py'), *Path('validation/tests').glob('test_*.py')])
tests = [t for t in tests if t.stem != 'test_firstaid_arm']    # never ends (as in release.sh)
words = sys.argv[1:]
if words:
    tests = [t for t in tests if any(w in t.stem for w in words)]
if not tests:
    sys.exit('no such test')
tests.sort(key=lambda t: LONG.index(t.stem) if t.stem in LONG else len(LONG))


def run(test):
    start = time.time()
    with tempfile.TemporaryFile() as out:
        # own session: a timeout also stops the programs the test started
        child = subprocess.Popen([sys.executable, str(test)], stdout=out, stderr=out, start_new_session=True)
        try:
            code = child.wait(LIMIT)
        except subprocess.TimeoutExpired:
            os.killpg(child.pid, signal.SIGKILL)
            child.wait()
            code = 'stopped after %d s' % LIMIT
        out.seek(0)
        return test, code, time.time() - start, out.read().decode('utf-8', 'replace')


start, bad = time.time(), []
with ThreadPoolExecutor(JOBS) as pool:
    for future in as_completed([pool.submit(run, t) for t in tests]):
        test, code, seconds, text = future.result()
        print('%s %5.1f s  %s' % ('FAIL' if code else 'ok  ', seconds, test.stem), flush=True)
        if code:
            bad.append(test.stem)
            print('  exit: %s\n%s' % (code, text[-2500:]), flush=True)
print('%d of %d passed in %.0f s%s' % (len(tests) - len(bad), len(tests), time.time() - start,
                                       '; FAILED: ' + ', '.join(sorted(bad)) if bad else ''))
sys.exit(1 if bad else 0)
PY
