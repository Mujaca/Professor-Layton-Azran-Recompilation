#!/bin/sh
# LaytonAzran - Starter des Linux-Pakets; Gegenstueck zu starter.c.
#
#   ./LaytonAzran [dump.3ds] [--out <ordner>]     bauen, danach spielen; ohne
#                                                 Dump: spielen oder nachfragen
#   ./LaytonAzran dump.3ds --headless             nur bauen
#   ./LaytonAzran --prepare [--game=<dump>] [--out <ordner>]    fuer RecompLauncher
#   ./LaytonAzran --play [--out <ordner>] [Optionen fuer out/port ...]
#
# Ordner ohne --out: $RECOMPLAUNCHER_DATA/game, sonst game/ neben diesem Skript.
# Die Logik liegt in src/tools/builder.py. Nutzertexte englisch.
EXIT_NOT_BUILT=20     # recomplauncher.json exit_codes
TITLE="Professor Layton and the Azran Legacy"
pkg=$(dirname "$(readlink -f "$0")")
game=${RECOMPLAUNCHER_DATA:+$RECOMPLAUNCHER_DATA/game}
game=${game:-$pkg/game}

py() {
    # Einstellungen eines anderen Pythons des Nutzers fernhalten
    env -u PYTHONHOME -u PYTHONPATH PYTHONNOUSERSITE=1 PYTHONDONTWRITEBYTECODE=1 \
        "$pkg/python/bin/python3.12" -u "$pkg/src/tools/builder.py" "$@"
}
built() { [ -f "$game/built.txt" ] && [ -x "$game/out/port" ]; }
play() {
    if ! built; then
        echo "The game has not been built yet. Start LaytonAzran with your dump first." >&2
        exit $EXIT_NOT_BUILT
    fi
    cd "$game" && exec ./out/port "$@"
}
gui() { [ ! -t 1 ] && [ -n "$DISPLAY$WAYLAND_DISPLAY" ] && command -v zenity >/dev/null 2>&1; }

if [ "$1" = --play ]; then
    shift
    if [ "$1" = --out ] && [ $# -ge 2 ]; then game=$2; shift 2; fi
    play "$@"
fi

mode=build dump="" headless=0
while [ $# -gt 0 ]; do
    case $1 in
        --prepare) mode=prepare ;;
        --headless|--yes) headless=1 ;;
        --game=*) dump=${1#--game=} ;;
        --out) [ $# -ge 2 ] || { echo "--out needs a folder" >&2; exit 2; }; game=$2; shift ;;
        -h|--help) echo "Usage: LaytonAzran [dump.3ds] [--out <folder>] [--headless]"
                   echo "       LaytonAzran --play [--out <folder>]"; exit 0 ;;
        -*) echo "Unknown option: $1" >&2; exit 2 ;;
        *) dump=$1 ;;
    esac
    shift
done
mkdir -p "$game" || exit 2

if [ $mode = prepare ]; then
    if [ -n "$dump" ]; then py prepare --rom "$dump" --game "$game"
    else py prepare --game "$game"; fi
    exit $?
fi

if [ -z "$dump" ]; then
    [ $headless = 0 ] && built && play
    if [ -n "$DISPLAY$WAYLAND_DISPLAY" ] && command -v zenity >/dev/null 2>&1; then
        dump=$(zenity --file-selection --title="Choose your decrypted dump (.3ds)" \
               --file-filter="3DS dump | *.3ds *.cci *.3DS *.CCI" 2>/dev/null)
    elif [ -n "$DISPLAY$WAYLAND_DISPLAY" ] && command -v kdialog >/dev/null 2>&1; then
        dump=$(kdialog --title "Choose your decrypted dump (.3ds)" --getopenfilename "$HOME" "*.3ds *.cci" 2>/dev/null)
    elif [ -t 0 ]; then
        printf 'Path of your decrypted dump (.3ds): '
        read -r dump
    fi
    [ -n "$dump" ] || { echo "Usage: LaytonAzran <dump.3ds>" >&2; exit 2; }
fi

log=$game/builder.log
if [ $headless = 0 ] && gui; then
    # Ohne Terminal: Fortschritt im Fenster. Das Ergebnis steht im Protokoll.
    py build "$dump" --game "$game" 2>&1 | tee "$log" |
        sed -un 's/^@progress //p; s/^@step [^ ]* /# /p' |
        zenity --progress --title="$TITLE" --text="Building the game" --width=420 --auto-close --no-cancel 2>/dev/null
    if ! grep -q '^@done ' "$log"; then
        zenity --error --title="$TITLE" --no-markup --text="$(sed -n 's/^@error //p' "$log" | tail -n 1)
Log: $log" 2>/dev/null
        exit 2
    fi
else
    { py build "$dump" --game "$game" 2>&1; echo "@exit $?"; } | tee "$log" | sed -u '/^@exit /d'
    rc=$(sed -n 's/^@exit //p' "$log" | tail -n 1)
    [ "$rc" = 0 ] || exit "${rc:-2}"
fi
[ $headless = 1 ] || play
