#!/bin/sh
# Common development entry point for EasyJ2me (see AGENTS.md).
#   scripts/dev.sh test            run the pure-C unit tests and the SquashFS round-trip test
#   scripts/dev.sh jars            build the FreeJ2ME host jar and the MIDP API jar
#   scripts/dev.sh sample          build the original demo BeanSaga.jar
#   scripts/dev.sh build           build the desktop preview executable (Windows or Linux host)
#   scripts/dev.sh run [args...]   run the desktop preview (needs a display or SDL_VIDEODRIVER=dummy)
#   scripts/dev.sh package [TARGET] build the Gizlet OS package into dist/
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

python=${PYTHON:-}
if [ -z "$python" ]; then
    for cand in python3 python; do
        if command -v "$cand" >/dev/null 2>&1; then
            python=$cand
            break
        fi
    done
fi
[ -n "$python" ] || { echo "Python 3.11 or newer is required." >&2; exit 1; }

mode=${1:-}
if [ "$#" -gt 0 ]; then
    shift
fi

case "$mode" in
    test)
        "$python" scripts/dev.py test
        "$python" scripts/test_squashfs.py
        ;;
    jars)
        "$python" scripts/dev.py jars
        ;;
    sample)
        "$python" scripts/dev.py sample
        ;;
    build)
        "$python" scripts/dev.py preview
        ;;
    run)
        exec "$python" scripts/dev.py run "$@"
        ;;
    package)
        exec "$python" scripts/dev.py package "$@"
        ;;
    *)
        printf '%s\n' 'Usage: scripts/dev.sh {test|jars|sample|build|run|package} [arguments]' >&2
        exit 2
        ;;
esac
