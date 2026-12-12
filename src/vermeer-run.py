#!/usr/bin/env python3
"""Single launcher for Linux x86 and Windows programs on Vermeer."""
import argparse
import fcntl
import hashlib
import io
import json
import os
from pathlib import Path
import re
import secrets
import select
import signal
import shutil
import subprocess
import sys
import tempfile
import uuid
import zipfile

HOME = Path.home()
DATA = Path(os.environ.get("XDG_DATA_HOME") or HOME / ".local/share")
BASE = DATA / "vermeer-run"
PLAY = DATA / "vermeer-play"
CACHE = Path(os.environ.get("XDG_CACHE_HOME") or HOME / ".cache") / "vermeer-run"
FEX = PLAY / "fex/usr/bin/FEX"
GUEST = PLAY / "guest"
UMU = BASE / "bin/umu-run"
GUI = BASE / "bin/vermeer-run-qt"
GAMESCOPE = BASE / "gamescope/usr/games/gamescope"
HELPER = BASE / "bin/win-session.exe"
PROFILES = {
    "compatibility": {"TSOEnabled": "1", "VectorTSOEnabled": "1",
                      "MemcpySetTSOEnabled": "1", "MaxInst": "128"},
    "balanced": {},
    "gaming": {"DiskCache": "1", "MaxInst": "500"},
}
WIN_VERSIONS = ("default", "win11", "win10", "win81", "win8", "win7", "vista", "winxp", "winxp64", "win2k", "win98")
SYNC_MODES = ("auto", "ntsync", "fsync", "esync", "server")
WINE_TOOLS = ("winecfg", "regedit", "control")
TOGGLE = ("auto", "on", "off")
STEAM_PATH = r"C:\Program Files (x86)\Steam\steam.exe"
STEAM_CDN = "https://client-update.fastly.steamstatic.com"


def error(text):
    raise SystemExit(f"Vermeer Run: {text}")


def require(path):
    if not path.is_file():
        error(f"не найден файл {path}")
    return str(path)


def windows_path(path):
    return "Z:" + str(path).replace("/", "\\")


def path_in_prefix(prefix, path):
    try:
        local = path.relative_to(prefix / "pfx/drive_c")
    except ValueError:
        return windows_path(path)
    return "C:\\" + str(local).replace("/", "\\")


def is_pe(path):
    with path.open("rb") as stream:
        return stream.read(2) == b"MZ"


def kde_panel_size():
    env = dict(os.environ, QT_QPA_PLATFORM="wayland")
    if not env.get("WAYLAND_DISPLAY"):
        return None
    try:
        result = subprocess.run(["kscreen-doctor", "-j"], env=env, capture_output=True,
                                timeout=2, check=True)
        outputs = json.loads(result.stdout)["outputs"]
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        return None
    for output in outputs:
        if not output.get("name", "").startswith("DSI-") or not output.get("enabled"):
            continue
        size = output.get("size", {})
        width, height = size.get("width"), size.get("height")
        if isinstance(width, int) and isinstance(height, int) and width > 0 and height > 0:
            return f"{width}x{height}"
    return None


def resolution(value):
    value = value.strip()
    if value.lower() == "native":
        current = kde_panel_size()
        if current:
            return current
        drm = Path("/sys/class/drm")
        for connector in sorted(drm.glob("card*-DSI-*")):
            modes = (connector / "modes").read_text().splitlines()
            if modes and re.fullmatch(r"\d{3,4}x\d{3,4}", modes[0]):
                return modes[0]
        error("режим встроенного экрана недоступен, укажи размер вручную")
    match = re.fullmatch(r"([0-9]{2,4})\s*[xXхХ×]\s*([0-9]{2,4})", value)
    if match:
        width, height = map(int, match.groups())
        if 160 <= width <= 8192 and 120 <= height <= 8192:
            return f"{width}x{height}"
    error("укажи native или размер от 160×120 до 8192×8192, например 1536x864")


def play_command():
    sibling = Path(__file__).resolve().with_name("vermeer-play")
    return require(sibling if sibling.is_file() else HOME / ".local/bin/vermeer-play")


def proton_paths():
    result = subprocess.check_output([play_command(), "protons"], text=True)
    return dict(line.split("\t", 1) for line in result.splitlines() if "\t" in line)


def proton_path(selection):
    paths = proton_paths()
    if selection:
        if selection in paths:
            return paths[selection]
        error(f"Proton не найден: {selection}. Список: vermeer-run --list-protons")
    for name, path in paths.items():
        if name.startswith("GE-Proton"):
            return path
    if paths:
        return next(iter(paths.values()))
    error("установи Proton в GUI или командой vermeer-run --install-proton ge")


def profile_environment(profile, env):
    for name, value in PROFILES[profile].items():
        env["FEX_" + name.upper()] = value


def ntsync_available():
    try:
        device = os.open("/dev/ntsync", os.O_RDWR)
    except OSError:
        return False
    os.close(device)
    return True


def proton_sync_capabilities(runner):
    script = (Path(runner) / "proton").read_text(errors="replace")
    servers = (Path(runner) / "files").glob("bin*/wineserver")
    binaries = [server.read_bytes() for server in servers]
    def supported(value):
        return any(value in binary for binary in binaries)

    return {
        "ntsync": supported(b"PROTON_NO_NTSYNC") and supported(b"/dev/ntsync"),
        "fsync": "PROTON_NO_FSYNC" in script and supported(b"WINEFSYNC"),
        "esync": "PROTON_NO_ESYNC" in script and supported(b"WINEESYNC"),
    }


def apply_sync(mode, runner, env):
    if mode == "auto":
        return
    caps = proton_sync_capabilities(runner)
    if mode != "server" and not caps[mode]:
        error(f"режим {mode} недоступен в выбранной сборке Proton")
    if mode == "ntsync" and not ntsync_available():
        error("эта сессия не может открыть /dev/ntsync")
    if mode == "ntsync":
        env.pop("PROTON_NO_NTSYNC", None)
    else:
        env["PROTON_NO_NTSYNC"] = "1"
    env.update(PROTON_NO_FSYNC=str(int(mode != "fsync")),
               PROTON_NO_ESYNC=str(int(mode != "esync")))
    # Steam runtimes may omit a backend unavailable on the host.
    print(f"Синхронизация запрошена: {mode}", flush=True)


def diagnose():
    print(f"Ядро: {os.uname().release} ({os.uname().machine})")
    print("NTSync: " + ("/dev/ntsync доступен" if ntsync_available() else "устройство недоступно"))
    for name, path in proton_paths().items():
        modes = [mode for mode, supported in proton_sync_capabilities(path).items() if supported]
        print(f"{name}: " + (", ".join(modes) or "автоматический режим"))
    if Path("/dev/dri/renderD128").exists():
        print("GPU: доступен DRM render node. Фактический драйвер виден в MangoHud.")
    print(f"Журналы Proton: {BASE / 'logs'}")


def custom_environment(assignments, env):
    reserved = {"GAMEID", "PROTONPATH", "PROTON_VERB", "WINEPREFIX", "STEAM_COMPAT_DATA_PATH",
                "STEAM_COMPAT_INSTALL_PATH", "XDG_RUNTIME_DIR"}
    for assignment in assignments:
        key, separator, value = assignment.partition("=")
        if (not separator or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", key)
                or key in reserved or key.startswith("VERMEER_")):
            error(f"недопустимая переменная запуска: {key}")
        env[key] = value


def append_dxvk(env, entries):
    existing = env.get("DXVK_CONFIG", "").strip()
    env["DXVK_CONFIG"] = "; ".join(([existing] if existing else []) + entries)


def proton_environment(args, runner, env, name, ident):
    apply_sync(args.sync, runner, env)
    if args.renderer != "auto":
        env["PROTON_USE_WINED3D"] = str(int(args.renderer == "opengl"))
    if args.display != "auto":
        value = str(int(args.display == "wayland"))
        env.update(PROTON_ENABLE_WAYLAND=value, PROTON_USE_WAYLAND=value)
    if args.display == "wayland" and not env.get("WAYLAND_DISPLAY"):
        error("сеанс Wayland недоступен")
    if args.display == "wayland" and args.virtdesk:
        error("рабочий стол Wine использует XWayland")
    settings = []
    if args.fps:
        settings.extend(f"{key}.maxFrameRate = {args.fps}" for key in ("dxvk", "dxgi", "d3d9"))
    if args.vsync != "auto":
        interval = int(args.vsync == "on")
        settings.extend((f"dxgi.syncInterval = {interval}", f"d3d9.presentInterval = {interval}"))
    if settings:
        append_dxvk(env, settings)
    if args.shader_cache == "on":
        cache = CACHE / name
        cache.mkdir(parents=True, exist_ok=True)
        env.update(DXVK_SHADER_CACHE="1", DXVK_SHADER_CACHE_PATH=str(cache),
                   VKD3D_SHADER_CACHE_PATH=str(cache), MESA_SHADER_CACHE_DISABLE="false")
    elif args.shader_cache == "off":
        env.update(DXVK_SHADER_CACHE="0", VKD3D_SHADER_CACHE_PATH="0",
                   MESA_SHADER_CACHE_DISABLE="true")
    if args.no_d3d12:
        overrides = env.get("WINEDLLOVERRIDES", "").strip(";")
        env["WINEDLLOVERRIDES"] = ";".join(filter(None, (overrides, "d3d12,d3d12core=")))
    if args.proton_log:
        logs = BASE / "logs" / ident
        logs.mkdir(parents=True, exist_ok=True)
        env.update(PROTON_LOG="1", PROTON_LOG_DIR=str(logs))
        print(f"Журнал Proton: {logs}", flush=True)


def add_hud(env, windows):
    env["MANGOHUD"] = "1"
    env.setdefault("MANGOHUD_CONFIG",
                   "fps,frametime,frame_timing,gpu_stats,gpu_temp,cpu_stats,cpu_temp,ram")
    if windows:
        manifest = BASE / "mangohud/share/vulkan/implicit_layer.d"
        if list(manifest.glob("MangoHud*.json")):
            env["VK_ADD_IMPLICIT_LAYER_PATH"] = str(manifest)
        else:
            data_dirs = env.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share").split(os.pathsep)
            if not any(list(Path(folder, "vulkan/implicit_layer.d").glob("MangoHud*.json"))
                       for folder in data_dirs if folder):
                error("ARM64 MangoHud ещё не установлен")
        env["PRESSURE_VESSEL_IMPORT_VULKAN_LAYERS"] = "1"


def linux_launch(path, args, env):
    with path.open("rb") as stream:
        header = stream.read(20)
    if len(header) != 20 or header[:4] != b"\x7fELF":
        error("выбери исполняемый ELF или AppImage")
    machine = int.from_bytes(header[18:20], "little" if header[5] == 1 else "big")
    if machine == 183:
        return [str(path), *args.arguments]
    if machine not in (3, 62):
        error("поддерживаются Linux ELF для x86, x86-64 и ARM64")
    if not (GUEST / "usr/lib").is_dir():
        error(f"не найден гостевой x86 rootfs: {GUEST}")
    env.update(FEX_ROOTFS=str(GUEST),
               PATH=str(FEX.parent) + os.pathsep + env.get("PATH", os.defpath),
               FEX_THUNKCONFIG=str(BASE / "fex-graphics.json"))
    if path.suffix.lower() == ".appimage":
        env["APPIMAGE_EXTRACT_AND_RUN"] = "1"
    return [require(FEX), str(path), *args.arguments]


def steam_is_x64(path):
    try:
        with path.open("rb") as stream:
            if stream.read(2) != b"MZ":
                return False
            stream.seek(0x3C)
            offset = int.from_bytes(stream.read(4), "little")
            stream.seek(offset)
            return stream.read(6) == b"PE\0\0\x64\x86"
    except FileNotFoundError:
        return False


def valve_download(name, limit):
    return subprocess.check_output(["curl", "-fsSL", "--retry", "2", "--max-time", "90",
                                    "--max-filesize", str(limit), f"{STEAM_CDN}/{name}"])


def steam64():
    cache = BASE / "downloads"
    cache.mkdir(parents=True, exist_ok=True)
    target = cache / "Steam64.exe"
    with (cache / "steam.lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if steam_is_x64(target):
            return target
        manifest = valve_download("steam_client_win64", 1024 * 1024)
        entry = re.search(rb'"file"\s+"(steam_win64\.zip\.[0-9a-f]{40})"\s*'
                          rb'"size"\s+"([0-9]+)"\s*"sha2"\s+"([0-9a-f]{64})"', manifest)
        if not entry:
            error("в манифесте Valve отсутствует установщик Steam x64")
        name, size, digest = entry.groups()
        if not 0 < int(size) <= 12 * 1024 * 1024:
            error("неожиданный размер архива Steam x64")
        archive = valve_download(name.decode("ascii"), int(size))
        if len(archive) != int(size) or hashlib.sha256(archive).hexdigest().encode("ascii") != digest:
            error("не совпала контрольная сумма архива Steam x64")
        with zipfile.ZipFile(io.BytesIO(archive)) as package:
            if package.getinfo("steam.exe").file_size > 16 * 1024 * 1024:
                error("неожиданный размер Steam.exe")
            data = package.read("steam.exe")
        pending = target.with_suffix(".part")
        try:
            pending.write_bytes(data)
            if not steam_is_x64(pending):
                error("Valve вернула Steam.exe другой архитектуры")
            pending.chmod(0o755)
            pending.replace(target)
        finally:
            pending.unlink(missing_ok=True)
    return target


def prepare_steam(prefix):
    folder = prefix / "pfx/drive_c/Program Files (x86)/Steam"
    target = folder / "steam.exe"
    uppercase = folder / "Steam.exe"
    if not target.exists() and uppercase.is_file():
        target = uppercase
    if steam_is_x64(target):
        return
    print("Устанавливаю обновлятор Windows Steam x64 от Valve.", flush=True)
    bootstrap = steam64()
    folder.mkdir(parents=True, exist_ok=True)
    pending = target.with_suffix(".part")
    try:
        pending.write_bytes(bootstrap.read_bytes())
        pending.chmod(0o755)
        pending.replace(target)
    finally:
        pending.unlink(missing_ok=True)


def make_unit(argv, env, cwd, name):
    env_args = [f"--setenv={key}={value}" for key, value in env.items()
                if key not in os.environ or os.environ[key] != value
                or key.startswith(("FEX_", "WINE", "PROTON_", "DXVK_", "VK_", "MANGOHUD",
                                   "STEAM_COMPAT", "UMU_", "VKD3D_", "MESA_",
                                   "DISPLAY", "XAUTHORITY", "WAYLAND_DISPLAY"))]
    command = ["systemd-run", "--user", "--quiet", "--wait", "--pipe", "--collect",
               f"--unit={name}", "--service-type=exec", "--property=KillMode=control-group",
               "--property=TimeoutStopSec=5s", f"--working-directory={cwd}",
               *env_args, "--", *argv]
    print(f"Сеанс {name}", flush=True)
    process = subprocess.Popen(command)

    def stop(_signum, _frame):
        subprocess.run(["systemctl", "--user", "stop", name], check=False,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if process.poll() is None:
            process.terminate()

    old = {sig: signal.signal(sig, stop) for sig in (signal.SIGINT, signal.SIGTERM)}
    try:
        return process.wait()
    finally:
        for sig, previous in old.items():
            signal.signal(sig, previous)


def run_on_private_display(size, argv):
    runtime = Path(os.environ["XDG_RUNTIME_DIR"]) / "vermeer-run"
    runtime.mkdir(mode=0o700, exist_ok=True)
    for number in range(90, 120):
        display = f":{number}"
        with (runtime / f"display-{number}.lock").open("a") as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except BlockingIOError:
                continue
            if Path(f"/tmp/.X{number}-lock").exists() or Path(f"/tmp/.X11-unix/X{number}").exists():
                continue
            with tempfile.TemporaryDirectory(prefix="display-", dir=runtime) as directory:
                auth = Path(directory) / "Xauthority"
                auth.touch(mode=0o600)
                subprocess.run(["xauth", "-q", "-f", str(auth), "add", display,
                                "MIT-MAGIC-COOKIE-1", secrets.token_hex(16)], check=True)
                ready, notify = os.pipe()
                try:
                    xwayland = subprocess.Popen(["Xwayland", display, "-nolisten", "tcp",
                        "-auth", str(auth), "-geometry", size, "-displayfd", str(notify)],
                        pass_fds=(notify,))
                finally:
                    os.close(notify)
                try:
                    if not select.select([ready], [], [], 12)[0] or not os.read(ready, 32).strip():
                        error("Xwayland не открыл виртуальный дисплей")
                    environment = dict(os.environ, DISPLAY=display, XAUTHORITY=str(auth),
                                       PROTON_ENABLE_WAYLAND="0", PROTON_USE_WAYLAND="0")
                    environment.pop("WAYLAND_DISPLAY", None)
                    print(f"Виртуальный дисплей {size}", flush=True)
                    app = subprocess.Popen(argv, env=environment)
                    while xwayland.poll() is None:
                        try:
                            return app.wait(timeout=0.3)
                        except subprocess.TimeoutExpired:
                            continue
                    if app.poll() is None:
                        app.terminate()
                    return app.wait(timeout=8)
                finally:
                    os.close(ready)
                    if xwayland.poll() is None:
                        xwayland.terminate()
                        xwayland.wait(timeout=5)
    error("не удалось выделить номер виртуального дисплея")


def gamescope_command(size, command, env):
    width, height = size.split("x")
    binary = str(GAMESCOPE) if GAMESCOPE.is_file() else shutil.which("gamescope")
    if not binary:
        error("установи Gamescope для полноэкранного режима")
    if GAMESCOPE.is_file():
        share = GAMESCOPE.parent.parent / "share"
        env["PATH"] = str(GAMESCOPE.parent) + os.pathsep + env.get("PATH", os.defpath)
        env["XDG_DATA_DIRS"] = str(share) + os.pathsep + env.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share")
    env.update(PROTON_ENABLE_WAYLAND="0", PROTON_USE_WAYLAND="0",
               DISABLE_GAMESCOPE_WSI="1")
    print(f"Полноэкранный режим с сохранением пропорций · {size}", flush=True)
    return [binary, "--backend", "wayland", "--fullscreen", "--scaler", "fit",
            "--nested-width", width, "--nested-height", height, "--", *command]


def run_windows(path, args, env, ident):
    if path and not is_pe(path):
        error("ожидается исполняемый Windows-файл .exe")
    default = re.sub(r"[^\w.-]+", "-", path.stem).strip(".-") if path else "program"
    name = args.prefix or ("steam" if args.steam else default or "program")
    if not re.fullmatch(r"[\w.-]+", name) or name in (".", ".."):
        error("имя префикса должно быть без разделителей пути")
    prefix = BASE / "prefixes" / name
    prefix.mkdir(parents=True, exist_ok=True)
    runner = proton_path(args.proton)
    print(f"ARM64 Proton: {Path(runner).name} · префикс {name}", flush=True)
    env.update(WINEPREFIX=str(prefix), PROTONPATH=runner, GAMEID="umu-default",
               PROTON_VERB="run", VERMEER_EVENT=f"VermeerRun-{ident}")
    proton_environment(args, runner, env, name, ident)
    cwd = args.workdir or (path.parent if path else HOME)
    if path:
        env.update(VERMEER_GAME=path_in_prefix(prefix, path), VERMEER_WORKING_DIR=path_in_prefix(prefix, cwd),
                   VERMEER_ARGUMENTS=subprocess.list2cmdline(args.arguments))
        if args.win_version:
            env["VERMEER_WINDOWS_VERSION"] = args.win_version
    if args.wine_tool:
        directory = r"C:\windows" if args.wine_tool == "regedit" else r"C:\windows\system32"
        env["VERMEER_GAME"] = f"{directory}\\{args.wine_tool}.exe"
    desktop = resolution(args.resolution) if args.virtdesk else None
    repo_in_gamescope = desktop and args.fullscreen and args.steam_appid == 3241660
    if args.steam:
        # Match the executable path before Proton's generic steam.exe=b rule.
        overrides = env.get("WINEDLLOVERRIDES", "").strip(";")
        steam_overrides = "*steam.exe=n;steamclient,steamclient64=n"
        env["WINEDLLOVERRIDES"] = ";".join(filter(None, (overrides, steam_overrides)))
        env["PROTON_DISABLE_LSTEAMCLIENT"] = "1"
        env["VERMEER_STEAM"] = STEAM_PATH
        steam_args = ["-cef-disable-gpu", *args.steam_arg]
        if args.steam_appid:
            steam_args.extend(("-applaunch", str(args.steam_appid)))
            if repo_in_gamescope:
                # Unity may persist a transient 1x1 window in its PlayerPrefs.
                # Gamescope provides fullscreen independently of the game window.
                width, height = desktop.split("x")
                steam_args.extend(("-screen-fullscreen", "0", "-screen-width", width,
                                   "-screen-height", height))
            steam_args.extend(args.arguments)
        if steam_args:
            env["VERMEER_STEAM_ARGS"] = subprocess.list2cmdline(steam_args)
    command = [require(UMU), require(HELPER)]
    if desktop:
        if not repo_in_gamescope:
            env["VERMEER_DESKTOP"] = "Vermeer-" + name + "," + desktop
        if args.fullscreen:
            command = gamescope_command(desktop, command, env)
        else:
            command = [sys.executable, __file__, "--session-display", desktop, *command]
    with (prefix / "session.lock").open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            error(f"префикс {name} уже используется")
        if args.steam:
            prepare_steam(prefix)
        with tempfile.TemporaryDirectory(prefix="session-", dir=BASE) as work:
            report = Path(work) / "result.txt"
            env["VERMEER_REPORT"] = windows_path(report)
            code = make_unit(command, env, cwd,
                             "vermeer-run-" + ident)
            if report.exists():
                message = report.read_text(encoding="utf-8-sig", errors="replace")
                print(message, end="")
                outcome = ("Windows Steam launcher exited" if args.steam and not path
                           else "Windows application exited")
                match = re.search(rf"{outcome} \((\d+)\)", message)
                if match:
                    return int(match.group(1)) & 255
            if code == 0 and (path or args.wine_tool or not report.exists()):
                error("Windows завершился до запуска выбранного приложения")
            return code


def main():
    if sys.argv[1:2] == ["--session-display"]:
        def exit_display(signum, _frame):
            raise SystemExit(128 + signum)

        signal.signal(signal.SIGTERM, exit_display)
        signal.signal(signal.SIGINT, exit_display)
        return run_on_private_display(sys.argv[2], sys.argv[3:])
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--win", action="store_true", help="Windows через ARM64 Proton")
    parser.add_argument("--steam", action="store_true", help="Windows Steam в том же префиксе")
    parser.add_argument("--virtdesk", action="store_true", help="виртуальный рабочий стол Wine")
    parser.add_argument("--fullscreen", action="store_true", help="полный экран с сохранением пропорций")
    parser.add_argument("--mangohud", action="store_true", help="FPS и время кадра")
    parser.add_argument("--resolution", default="1280x720", help="native или свои ширинаxвысота виртуального рабочего стола")
    parser.add_argument("--proton", help="версия из --list-protons")
    parser.add_argument("--prefix", help="имя Wine-префикса")
    parser.add_argument("--profile", choices=PROFILES, default="balanced", help="профиль FEX")
    parser.add_argument("--win-version", choices=WIN_VERSIONS, help="версия Windows для выбранного EXE, default сбрасывает")
    parser.add_argument("--sync", choices=SYNC_MODES, default="auto", help="синхронизация потоков Windows")
    parser.add_argument("--renderer", choices=("auto", "vulkan", "opengl"), default="auto", help="DXVK или WineD3D")
    parser.add_argument("--display", choices=("auto", "x11", "wayland"), default="auto", help="драйвер окон Wine")
    parser.add_argument("--fps", type=int, default=0,
                        help="лимит FPS DXVK: -1 без лимита, 0 настройки игры")
    parser.add_argument("--vsync", choices=TOGGLE, default="auto", help="переопределение VSync DXVK")
    parser.add_argument("--shader-cache", choices=TOGGLE, default="auto", help="кэш шейдеров DXVK, VKD3D, Mesa")
    parser.add_argument("--no-d3d12", action="store_true", help="отключить Direct3D 12")
    parser.add_argument("--workdir", type=Path, help="рабочая папка процесса")
    parser.add_argument("--env", action="append", default=[], metavar="KEY=VALUE", help="переменная сеанса, можно указать несколько раз")
    parser.add_argument("--wine-tool", choices=WINE_TOOLS, help="системная утилита выбранного префикса")
    parser.add_argument("--steam-appid", type=int, help="открыть игру из библиотеки Windows Steam")
    parser.add_argument("--steam-arg", action="append", default=[], help="добавить аргумент Windows Steam")
    parser.add_argument("--proton-log", action="store_true", help="сохранить подробный журнал Proton")
    parser.add_argument("--add-to-library", metavar="NAME", help="сохранить файл и параметры как ярлык")
    parser.add_argument("--diagnose", action="store_true", help="проверить ядро и установленные Proton")
    parser.add_argument("--list-protons", action="store_true")
    parser.add_argument("--install-proton", choices=("ge", "cachy"))
    parser.add_argument("--proton-tag", help="точный тег релиза при установке")
    parser.add_argument("program", nargs="?")
    parser.add_argument("arguments", nargs=argparse.REMAINDER)
    args = parser.parse_args()

    if args.diagnose:
        diagnose()
        return 0
    if args.list_protons:
        subprocess.run([play_command(), "protons"], check=True)
        return 0
    if args.install_proton:
        command = [play_command(), "proton-install", args.install_proton]
        if args.proton_tag:
            command.append(args.proton_tag)
        return subprocess.run(command).returncode
    if not sys.argv[1:]:
        binary = require(GUI)
        os.execv(binary, [binary])
    if args.steam_appid is not None:
        if not args.win or not 0 < args.steam_appid <= 4294967295 or args.program:
            parser.error("--steam-appid требует --win, положительный App ID и запуск без EXE")
        args.steam = True
    if args.fullscreen:
        args.virtdesk = True
        if args.display == "auto":
            args.display = "x11"
    if (args.steam or args.virtdesk or args.wine_tool) and not args.win:
        parser.error("--steam, --virtdesk и --wine-tool используются вместе с --win")
    if args.steam_arg and not args.steam:
        parser.error("--steam-arg используется вместе с --steam")
    if args.wine_tool and (args.program or args.steam):
        parser.error("--wine-tool открывается отдельно в выбранном префиксе")
    if not args.win and (args.win_version or args.sync != "auto" or args.renderer != "auto"
                         or args.display != "auto" or args.fps or args.vsync != "auto"
                         or args.shader_cache != "auto" or args.no_d3d12 or args.proton_log
                         or args.prefix or args.proton):
        parser.error("настройки Proton используются вместе с --win")
    if args.win_version and not args.program:
        parser.error("--win-version применяется к выбранному EXE")
    if not args.program and not args.steam and not args.wine_tool:
        parser.error("укажи файл приложения или добавь --win --steam")
    if not -1 <= args.fps <= 360:
        parser.error("--fps должен быть от -1 до 360")
    if args.add_to_library and not args.program:
        parser.error("--add-to-library требует путь к программе")
    if args.workdir:
        args.workdir = args.workdir.expanduser().resolve()
        if not args.workdir.is_dir():
            error(f"рабочая папка отсутствует: {args.workdir}")

    if args.program:
        path = Path(args.program).expanduser().resolve()
        require(path)
    else:
        path = None
    if args.add_to_library:
        saved_resolution = args.resolution
        if args.virtdesk and saved_resolution.strip().lower() != "native":
            saved_resolution = resolution(saved_resolution)
        values = {
            "name": args.add_to_library, "mode": int(args.win), "runner": args.proton or "",
            "prefix": args.prefix or "", "profile": args.profile, "steam": args.steam,
            "desktop": args.virtdesk, "fullscreen": args.fullscreen, "resolution": saved_resolution,
            "fps": args.fps, "version": args.win_version or "", "sync": args.sync,
            "renderer": args.renderer, "display": args.display, "vsync": args.vsync,
            "shaderCache": args.shader_cache, "noD3d12": args.no_d3d12, "hud": args.mangohud,
            "arguments": subprocess.list2cmdline(args.arguments),
            "steamOptions": subprocess.list2cmdline(args.steam_arg),
            "workdir": str(args.workdir or ""), "environment": "\n".join(args.env),
            "protonLog": args.proton_log,
        }
        return subprocess.run([require(GUI), "--import-shortcut", str(path),
                               json.dumps(values, ensure_ascii=False)]).returncode
    BASE.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    profile_environment(args.profile, env)
    if args.mangohud:
        add_hud(env, args.win)
    custom_environment(args.env, env)
    ident = uuid.uuid4().hex[:12]
    if args.win:
        return run_windows(path, args, env, ident)
    return make_unit(linux_launch(path, args, env), env, args.workdir or path.parent, "vermeer-run-" + ident)


if __name__ == "__main__":
    raise SystemExit(main())
