# Vermeer Run

[English](README.md) · **Русский** · [Українська](README.uk.md)

Лаунчер Qt для Xiaomi Vermeer с Gentoo ARM64. Приложения Linux x86 и x86-64 запускаются через FEX, а программы Windows и Steam — через ARM64 Proton. В библиотеке можно сохранить параметры запуска для каждой игры.

## Установка

Лаунчер проверен на Gentoo ARM64 с glibc, Plasma на Wayland с XWayland, Turnip Vulkan и пользовательской сессией systemd. Для установки нужны Python 3.14, Qt 6 Widgets, CMake 3.22 или новее, компилятор C++20 и [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases). Gamescope нужен для полноэкранного режима с сохранением пропорций, MangoHud показывает FPS и время кадра.

~~~sh
git clone https://github.com/zuwwik/vermeer-run.git
cd vermeer-run
export PATH="$HOME/.local/bin:/path/to/llvm-mingw/bin:$PATH"
./install.sh
vermeer-run --install-proton ge --proton-tag GE-Proton11-17
vermeer-run --diagnose
~~~

`install.sh` собирает лаунчер и вспомогательную программу для Windows, проверяет и устанавливает UMU 1.4.4 и добавляет **Vermeer Run** в меню приложений. При необходимости укажи полный путь к `aarch64-w64-mingw32-clang` через `VERMEER_WINDOWS_CC`. Уже скачанный архив UMU можно передать первым аргументом `install.sh`.

## FEX и гостевая система Linux

Для приложений Linux x86 нужны FEX и гостевая файловая система x86-64. Ниже используется FEX 2612.1 для ARMv8.2 и [образ Arch Linux для FEX](https://rootfs.fex-emu.gg/). Понадобятся `curl`, GNU `ar`, `tar`, `zstd`, `unsquashfs` и `xxhsum`. Выполни команды из каталога репозитория. Если FEX уже установлен, сначала перемести существующий каталог `vermeer-play/fex`.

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

Если хочешь собрать закреплённую версию FEX на ARM64, установи зависимости по [инструкции FEX](https://wiki.fex-emu.com/index.php/Development:Setting_up_FEX). Выполни эти команды вместо установки готового пакета.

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

Эта сборка поддерживает программный рендеринг. Для проброса Vulkan или OpenGL используй готовый пакет или [инструкцию FEX по пробросу библиотек](https://wiki.fex-emu.com/index.php/Development:Setting_up_Library_Forwarding).

## Запуск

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

Первая команда открывает интерфейс. Steam скачивается при первом запуске. Для запуска по App ID войди в Windows Steam и установи игру. С параметром `--steam` клиент и указанный EXE запускаются в одном префиксе Wine. Для ARM64 Steam в `vermeer-play` нужна отдельная установка клиента.

Начни с профиля FEX `balanced`. Если игра не запускается, попробуй `--profile compatibility`. Разрешение можно задать через `--resolution native` или указать свой размер, например `960x540`. Для NTSync нужны модуль ядра, доступ к `/dev/ntsync` и поддержка в выбранной сборке Proton. Проверка доступна через `vermeer-run --diagnose`.

Префиксы и журналы лежат в `${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-run`. FEX и гостевая система хранятся в соседнем каталоге `vermeer-play`. Чтобы обновить лаунчер, выполни `git pull` и снова запусти `./install.sh`.
