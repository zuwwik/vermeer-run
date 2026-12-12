# Vermeer Run

Лаунчер Qt для запуска Linux x86 и Windows-программ на Xiaomi Vermeer под Gentoo ARM64. Он хранит отдельные префиксы и профили, запускает Windows Steam через Proton и позволяет выбирать разрешение, лимит FPS и параметры FEX для каждой игры.

## Установка на Vermeer

Нужны Gentoo ARM64 с glibc, KDE Wayland с XWayland, рабочий Vulkan Turnip, systemd с пользовательской сессией, Python 3.14, Qt 6 Widgets, CMake и компилятор C++20. Для Windows-помощника нужен компилятор aarch64-w64-mingw32-clang из [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases). Gamescope нужен для полноэкранного режима с сохранением пропорций, а MangoHud нужен для отображения FPS. Для распаковки пакета FEX и гостевого образа нужны GNU ar, tar, zstd, squashfs-tools и xxHash.

~~~sh
git clone https://github.com/zuwwik/vermeer-run.git
cd vermeer-run
export PATH="$HOME/.local/bin:/path/to/llvm-mingw/bin:$PATH"
./install.sh
vermeer-run --install-proton ge GE-Proton11-17
vermeer-run --diagnose
~~~

Можно передать полный путь к компилятору через VERMEER_WINDOWS_CC. Установщик собирает Qt GUI и Windows-помощник, проверяет SHA-256 релиза UMU 1.4.4, применяет две поправки для ARM64 и завершения сеанса, затем создаёт пункт **Vermeer Run** в меню KDE. Если архив UMU уже скачан, передай его путь первым аргументом в install.sh.

## FEX и гостевая система

На Vermeer проверен FEX **2612.1** для ARMv8.2 из официального PPA. Пакет распаковывается в пользовательский каталог. Для этой команды нужен чистый каталог FEX.

~~~sh
package=fex-emu-armv8.2_2612.1-1~j_arm64.deb
curl -fLO "https://ppa.launchpadcontent.net/fex-emu/fex/ubuntu/pool/main/f/fex-emu-armv8.2/$package"
printf '%s  %s\n' 1d96b03e057164d00e801e542475363c9aadb84d6f0c7aa9f591dd7877691582 "$package" | sha256sum -c
./scripts/install-fex.sh "$package"
~~~

Для Linux x86 нужен отдельный гостевой rootfs. На телефоне проверялся следующий образ Arch Linux из [каталога FEX](https://rootfs.fex-emu.gg/).

~~~sh
curl -fL --retry 2 -o ArchLinux.sqsh \
  https://rootfs.fex-emu.gg/ArchLinux/2026-08-11/ArchLinux.sqsh
test "$(xxhsum -H3 < ArchLinux.sqsh | awk '{print $NF}')" = 23350f949fc1413d
play_data="${XDG_DATA_HOME:-$HOME/.local/share}/vermeer-play"
mkdir -p "$play_data"
unsquashfs -d "$play_data/guest" ArchLinux.sqsh
vermeer-run "$play_data/guest/usr/bin/true"
~~~

Подмодуль upstream/FEX закрепляет исходники FEX 2612.1. Для сборки из исходников установи зависимости по [инструкции FEX](https://wiki.fex-emu.com/index.php/Development:Setting_up_FEX) и собери проект на ARM64.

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

Сборка выше рассчитана на запуск Linux ELF с программным рендером при необходимости. Для проброса Vulkan и OpenGL через FEX используй готовый пакет либо собери HostThunks и GuestThunks по [инструкции upstream](https://wiki.fex-emu.com/index.php/Development:Setting_up_Library_Forwarding). Отдельный ARM64 Steam из vermeer-play требует собственной установки клиента. Vermeer Run использует Windows Steam, который загружается при первом запуске клиента.

## Использование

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

- **Библиотека** хранит ярлыки и параметры запуска. Двойное нажатие использует сохранённые параметры, а **Запустить…** открывает настройки этого запуска.
- **Только Steam** открывает клиент с отдельным профилем. Для Steam-игры сначала войди в свой аккаунт и установи игру, затем добавь её Steam App ID в разделе **Настройки → Windows**.
- **Полный экран с сохранением пропорций** использует Gamescope. Лаунчер поддерживает комплектную копию Gamescope и стандартную установку из PATH.
- **Профиль FEX** меняется отдельно от настроек рендера и лимита FPS. Начни с Balanced. Проблемы совместимости можно проверить режимом Compatibility.
- **NTSync** требует модуля ядра, доступного устройства /dev/ntsync и поддержки в выбранной сборке Proton. Проверка доступности есть в vermeer-run --diagnose.

Лаунчер хранит префиксы и журналы в vermeer-run внутри XDG_DATA_HOME, по умолчанию в ~/.local/share. Гостевая система FEX лежит отдельно в vermeer-play. При обновлении самого лаунчера достаточно обновить checkout и снова выполнить ./install.sh.

## Исходники

В src находятся Qt GUI, команды Python и Windows-помощник на C. В config находятся общие настройки FEX и пример настройки NTSync для ядра. Исходники FEX доступны через подмодуль на условиях лицензии upstream. UMU, Proton, Steam и гостевой rootfs устанавливаются из соответствующих источников отдельно.
