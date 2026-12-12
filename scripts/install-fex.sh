#!/usr/bin/env bash
set -euo pipefail

if (( $# != 1 )); then
    echo "Usage: $0 FEX_ARM64_DEB_OR_STAGED_INSTALL_DIRECTORY" >&2
    exit 2
fi

project=$(cd -- "$(dirname -- "$0")/.." && pwd)
base="${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-play"
mkdir -p -- "$base"
stage=$(mktemp -d "$base/.fex.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
if [[ -d $1 ]]; then
    cp -a -- "$1/." "$stage/"
else
    archive=$(realpath -- "$1")
    member=$(ar t "$archive" | awk '/^data\.tar(\.(xz|gz|zst))?$/ { print }')
    case "$member" in
        data.tar.xz) tar_filter=(--xz) ;;
        data.tar.gz) tar_filter=(--gzip) ;;
        data.tar.zst) tar_filter=(--zstd) ;;
        data.tar) tar_filter=() ;;
        *) echo "Unsupported FEX package archive" >&2; exit 1 ;;
    esac
    ar p "$archive" "$member" | tar -x -C "$stage" --no-same-owner -f - "${tar_filter[@]}"
fi
python3 - "$stage/usr/bin/FEX" <<'PY'
from pathlib import Path
import sys

path = Path(sys.argv[1])
if not path.is_file():
    raise SystemExit("FEX installation does not contain usr/bin/FEX")
with path.open("rb") as file:
    header = file.read(20)
if header[:6] != b"\x7fELF\x02\x01" or header[18:20] != b"\xb7\x00":
    raise SystemExit("FEX must be an AArch64 ELF")
PY
if [[ -e $base/fex || -L $base/fex ]]; then
    echo "FEX is already installed at $base/fex. Move it aside before updating." >&2
    exit 1
fi
mv -T -- "$stage" "$base/fex"
mkdir -p -- "$base/fex-config"
for name in graphics software; do
    if [[ ! -e $base/fex-config/$name.json ]]; then
        install -m644 -- "$project/config/$name.json" "$base/fex-config/"
    fi
done
database="$base/fex/usr/share/fex-emu/ThunksDB.json"
if [[ -f $database && ! -e $base/fex-config/ThunksDB.json ]]; then
    install -m644 -- "$database" "$base/fex-config/"
fi
printf 'Installed %s\n' "$base/fex/usr/bin/FEX"
