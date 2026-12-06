#!/bin/sh
# Runs the suite. The tests drive sapi() on ext-phasync's coroutines, so ext-phasync's module is needed:
#   PHASYNC_SO=/path/to/ext-phasync/modules/phasync.so tools/run-tests.sh [TESTS="..."]
# It is linked into modules/ (the tests, and the PHP children they start, load it from extension_dir).
set -e
cd "$(dirname "$0")/.."
: "${PHASYNC_SO:?set PHASYNC_SO to a built ext-phasync modules/phasync.so}"
ln -sf "$PHASYNC_SO" modules/phasync.so
if [ $# -eq 0 ]; then set -- TESTS=tests/; fi
# run-tests.php only warns about a test path that does not exist, and passes: fail here instead
for a; do
  case $a in TESTS=*) for t in ${a#TESTS=}; do [ -e "$t" ] || { echo "tools/run-tests.sh: $t does not exist" >&2; exit 1; }; done ;; esac
done
NO_INTERACTION=1 REPORT_EXIT_STATUS=1 make test "$@"
