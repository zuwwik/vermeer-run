#!/usr/bin/env bash
set -euo pipefail

project=$(cd -- "$(dirname -- "$0")" && pwd)
data="${XDG_DATA_HOME:-$HOME/.local/share}"
bin="$HOME/.local/bin"
app="$data/vermeer-run"
windows_cc="${VERMEER_WINDOWS_CC:-aarch64-w64-mingw32-clang}"
umask 022

if (( $# > 1 )); then
    echo "Usage: $0 [umu-launcher-1.4.4-zipapp.tar]" >&2
    exit 2
fi
command -v "$windows_cc" >/dev/null || {
    echo "Install llvm-mingw or set VERMEER_WINDOWS_CC to its aarch64-w64-mingw32-clang." >&2
    exit 1
}

build=$(mktemp -d)
trap 'rm -rf -- "$build"' EXIT
cmake -S "$project/src" -B "$build/gui" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build/gui" --parallel "${VERMEER_BUILD_JOBS:-2}"
"$windows_cc" -O2 -Wall -Wextra -Werror -municode -mwindows "$project/src/win-session.c" \
    -o "$build/win-session.exe" -ladvapi32
python3 "$project/scripts/install-umu.py" "$build/umu-run" "$@"

mkdir -p -- "$bin" "$app/bin" "$data/applications"
install -m755 -- "$project/src/vermeer-run.py" "$bin/vermeer-run"
install -m755 -- "$project/src/vermeer-play" "$bin/vermeer-play"
install -m755 -- "$build/gui/vermeer-run-qt" "$build/win-session.exe" "$build/umu-run" "$app/bin/"
install -m644 -- "$project/config/fex-graphics.json" "$app/"
python3 - "$data/applications/vermeer-run.desktop" "$bin/vermeer-run" <<'PY'
from pathlib import Path
import sys

path, command = sys.argv[1:]
command = command.replace("\\", "\\\\\\\\").replace('"', '\\\\"').replace(
    "$", "\\\\$").replace("\x60", "\\\\\x60").replace("%", "%%")
Path(path).write_text(
    "[Desktop Entry]\nType=Application\nName=Vermeer Run\n"
    "Exec=\"" + command + "\"\nIcon=applications-games\n"
    "Terminal=false\nCategories=Game;\n"
)
PY
printf 'Installed %s\n' "$bin/vermeer-run"
