# Vermeer Run

**English** · [Русский](README.ru.md) · [Українська](README.uk.md)

Qt launcher for Xiaomi Vermeer running Gentoo ARM64. It runs x86 and x86-64 Linux apps through FEX and Windows apps and Steam through ARM64 Proton. The library saves launch settings for each game.

## Install

The tested setup uses Gentoo ARM64 with glibc, Plasma on Wayland with XWayland, Turnip Vulkan and a systemd user session. The installer needs Python 3.14, Qt 6 Widgets, CMake 3.22+, a C++20 compiler and [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases). Gamescope provides aspect-ratio-preserving fullscreen, and MangoHud shows FPS and frame times.

~~~sh
git clone https://github.com/zuwwik/vermeer-run.git
cd vermeer-run
export PATH="$HOME/.local/bin:/path/to/llvm-mingw/bin:$PATH"
./install.sh
vermeer-run --install-proton ge --proton-tag GE-Proton11-17
vermeer-run --diagnose
~~~

`install.sh` builds the launcher and its Windows helper, verifies and installs UMU 1.4.4, and adds **Vermeer Run** to the application menu. Set `VERMEER_WINDOWS_CC` to the full path to `aarch64-w64-mingw32-clang` if needed. You can pass an already downloaded UMU archive as the first argument to `install.sh`.

## FEX and the Linux guest

Linux x86 apps need FEX and an x86-64 guest filesystem. The setup below uses FEX 2612.1 for ARMv8.2 and the [FEX Arch Linux image](https://rootfs.fex-emu.gg/). It needs `curl`, GNU `ar`, `tar`, `zstd`, `unsquashfs` and `xxhsum`. Run it from the repository. If FEX is already installed, move the existing `vermeer-play/fex` directory aside first.

~~~sh
package=fex-emu-armv8.2_2612.1-1~j_arm64.deb
curl -fLO "https://ppa.launchpadcontent.net/fex-emu/fex/ubuntu/pool/main/f/fex-emu-armv8.2/$package"
printf '%s  %s\n' 1d96b03e057164d00e801e542475363c9aadb84d6f0c7aa9f591dd7877691582 "$package" |
  sha256sum -c - && ./scripts/install-fex.sh "$package"
~~~

~~~sh
curl -fL --retry 2 -o ArchLinux.sqsh \
  https://rootfs.fex-emu.gg/ArchLinux/2026-08-11/ArchLinux.sqsh
play_data="${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-play"
test "$(xxhsum -H3 < ArchLinux.sqsh | awk '{print $NF}')" = 23350f949fc1413d &&
  mkdir -p "$play_data" &&
  unsquashfs -d "$play_data/guest" ArchLinux.sqsh
vermeer-run "$play_data/guest/usr/bin/true"
~~~

To build the pinned FEX source on ARM64, install the dependencies in the [FEX build guide](https://wiki.fex-emu.com/index.php/Development:Setting_up_FEX). Use this in place of installing the package above.

~~~sh
git submodule update --init --recursive
cmake -S upstream/FEX -B build/fex -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
  -DCMAKE_INSTALL_LIBDIR=lib/aarch64-linux-gnu \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  -DBUILD_TESTING=OFF -DBUILD_THUNKS=OFF
cmake --build build/fex --parallel 2
DESTDIR="$PWD/build/fex-stage" cmake --install build/fex
./scripts/install-fex.sh "$PWD/build/fex-stage"
~~~

This build supports software rendering. For Vulkan or OpenGL forwarding, use the packaged FEX build or follow the [FEX library forwarding guide](https://wiki.fex-emu.com/index.php/Development:Setting_up_Library_Forwarding).

## Launch

~~~sh
vermeer-run
vermeer-run ./linux-x86-app
vermeer-run --win ./game.exe
vermeer-run --win --steam
vermeer-run --win --steam --fullscreen --resolution 1280x720 ./game.exe
vermeer-run --win --steam-appid 3241660 --fullscreen --resolution 960x540
vermeer-run --win --virtdesk --resolution 960x540 --fps 40 --mangohud ./game.exe
vermeer-run --win --proton GE-Proton11-17-aarch64 --win-version win7 ./legacy.exe
vermeer-run --list-protons
~~~

The first command opens the GUI. Steam downloads on its first launch. Sign in and install your game in Windows Steam before using its App ID. With `--steam` and an EXE, the client and the game share a Wine prefix. The ARM64 Steam option in `vermeer-play` uses a separate client installation.

Start with the balanced FEX profile. Try `--profile compatibility` for a game that fails to start. Use `--resolution native` or specify a size such as `960x540`. NTSync needs a kernel driver, access to `/dev/ntsync` and a Proton build that supports it. Check with `vermeer-run --diagnose`.

Prefixes and logs are under `${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-run`. FEX and the guest filesystem are under `vermeer-play` in the same data directory. To update the launcher, pull the repository and run `./install.sh` again.
