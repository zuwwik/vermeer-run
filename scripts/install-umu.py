#!/usr/bin/env python3
"""Install the pinned UMU launcher with the Vermeer runtime fixes."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile
import zipfile


VERSION = "1.4.4"
ARCHIVE = f"umu-launcher-{VERSION}-zipapp.tar"
URL = f"https://github.com/Open-Wine-Components/umu-launcher/releases/download/{VERSION}/{ARCHIVE}"
SHA256 = "eb590691841f7fad3fc3ad8fd5db4ccb87849fe7948e62b28ece7a4ee48cc851"
PATCHES = {
    "umu/umu_runtime.py": (
        b"        local_ver = versions[name]\n",
        b"        local_ver = versions[name] if name in versions else versions[name.removesuffix('-arm64')]\n",
    ),
    "umu/umu_run.py": (
        b"    for p in pstree:\n        os.kill(p, sig)\n",
        b"    for p in pstree:\n        with suppress(ProcessLookupError):\n            os.kill(p, sig)\n",
    ),
}


def install(destination, archive=None):
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".umu-", dir=destination.parent) as work:
        staging = Path(work)
        if archive is None:
            archive = staging / ARCHIVE
            subprocess.run(["curl", "-fL", "--retry", "2", "-o", str(archive), URL], check=True)
        with archive.open("rb") as stream:
            if hashlib.file_digest(stream, "sha256").hexdigest() != SHA256:
                raise SystemExit("UMU archive SHA-256 mismatch")
        original = staging / "original"
        with tarfile.open(archive, "r:") as stream:
            candidates = [member for member in stream.getmembers()
                          if member.isfile() and Path(member.name).name == "umu-run"]
            if len(candidates) != 1:
                raise SystemExit("UMU archive must contain exactly one umu-run")
            with stream.extractfile(candidates[0]) as binary:
                original.write_bytes(binary.read())
        modified = staging / "umu-run"
        with original.open("rb") as stream:
            shebang = stream.readline()
        if not shebang.startswith(b"#!"):
            raise SystemExit("UMU archive is missing the zipapp launcher")
        modified.write_bytes(shebang)
        with zipfile.ZipFile(original) as inp, zipfile.ZipFile(modified, "a") as out:
            if not PATCHES.keys() <= set(inp.namelist()):
                raise SystemExit("UMU archive is missing the expected source files")
            for entry in inp.infolist():
                content = inp.read(entry)
                if entry.filename in PATCHES:
                    before, after = PATCHES[entry.filename]
                    if content.count(before) != 1:
                        raise SystemExit(f"Unexpected source for {entry.filename}")
                    content = content.replace(before, after)
                out.writestr(entry, content)
        modified.chmod(0o755)
        modified.replace(destination)


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        raise SystemExit("Usage: install-umu.py DESTINATION [UPSTREAM_ZIPAPP_TAR]")
    install(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) == 3 else None)
