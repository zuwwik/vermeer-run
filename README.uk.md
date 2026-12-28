# Vermeer Run

[English](README.md) · [Русский](README.ru.md) · **Українська**

Лаунчер Qt для Xiaomi Vermeer із Gentoo ARM64. Програми Linux x86 та x86-64 запускаються через FEX, а програми Windows і Steam — через ARM64 Proton. У бібліотеці можна зберегти параметри запуску для кожної гри.

## Встановлення

Лаунчер перевірено на Gentoo ARM64 із glibc, Plasma на Wayland із XWayland, Turnip Vulkan і сеансом користувача systemd. Для встановлення потрібні Python 3.14, Qt 6 Widgets, CMake 3.22 або новіший, компілятор C++20 і [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases). Gamescope забезпечує повноекранний режим зі збереженням пропорцій, а MangoHud показує FPS і час кадру.

~~~sh
git clone https://github.com/zuwwik/vermeer-run.git
cd vermeer-run
export PATH="$HOME/.local/bin:/path/to/llvm-mingw/bin:$PATH"
./install.sh
vermeer-run --install-proton ge --proton-tag GE-Proton11-17
vermeer-run --diagnose
~~~

`install.sh` збирає лаунчер і допоміжну програму для Windows, перевіряє та встановлює UMU 1.4.4 і додає **Vermeer Run** до меню програм. За потреби вкажи повний шлях до `aarch64-w64-mingw32-clang` через `VERMEER_WINDOWS_CC`. Уже завантажений архів UMU можна передати першим аргументом `install.sh`.

## FEX і гостьова система Linux

Для програм Linux x86 потрібні FEX і гостьова файлова система x86-64. Нижче використано FEX 2612.1 для ARMv8.2 та [образ Arch Linux для FEX](https://rootfs.fex-emu.gg/). Знадобляться `curl`, GNU `ar`, `tar`, `zstd`, `unsquashfs` і `xxhsum`. Виконай команди з каталогу репозиторію. Якщо FEX уже встановлено, спершу перемісти наявний каталог `vermeer-play/fex`.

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

Щоб зібрати зафіксовану версію FEX на ARM64, встанови залежності за [інструкцією FEX](https://wiki.fex-emu.com/index.php/Development:Setting_up_FEX). Виконай ці команди замість встановлення готового пакета.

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

Ця збірка підтримує програмний рендеринг. Для передавання викликів Vulkan або OpenGL використовуй готовий пакет або [інструкцію FEX із передавання викликів бібліотек](https://wiki.fex-emu.com/index.php/Development:Setting_up_Library_Forwarding).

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

Перша команда відкриває інтерфейс. Steam завантажується під час першого запуску. Для запуску за App ID увійди до Windows Steam і встанови гру. З параметром `--steam` клієнт і вказаний EXE запускаються в одному префіксі Wine. Для ARM64 Steam у `vermeer-play` потрібне окреме встановлення клієнта.

Почни з профілю FEX `balanced`. Якщо гра не запускається, спробуй `--profile compatibility`. Роздільну здатність можна задати через `--resolution native` або вказати свій розмір, наприклад `960x540`. Для NTSync потрібні модуль ядра, доступ до `/dev/ntsync` і підтримка у вибраній збірці Proton. Перевірка доступна через `vermeer-run --diagnose`.

Префікси й журнали лежать у `${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-run`. FEX і гостьова система зберігаються в сусідньому каталозі `vermeer-play`. Щоб оновити лаунчер, виконай `git pull` і знову запусти `./install.sh`.
