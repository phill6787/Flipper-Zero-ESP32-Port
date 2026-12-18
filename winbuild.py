#!/usr/bin/env python3
"""Cross-platform build/flash/monitor helper for Flipper-Zero-ESP32-Port.

Replaces the legacy _winbuild_*.bat and _winbuild_monitor*.py scripts with a
single Python CLI. Originally Windows-only; cross-build is portable across
any OS that has ESP-IDF installed and Python 3.6+. The bash-side build.sh
is unaffected.

Usage examples:
    python winbuild.py setup                          # install ESP-IDF python env (rare)
    python winbuild.py check                          # verify env activates
    python winbuild.py build                          # build T-Embed CC1101 firmware
    python winbuild.py build --board waveshare_c6
    python winbuild.py flash --port COM14
    python winbuild.py monitor --duration 60          # stream live output
    python winbuild.py monitor --duration 15 --reset  # pulse DTR/RTS reset (UART bridges only)
    python winbuild.py all --port COM14               # build + flash + monitor (boot log captured)
    python winbuild.py cross-build                    # build for ALL supported boards in sequence
    python winbuild.py cross-build --boards t_embed waveshare_c6

Env vars (overridable):
    ESP_IDF_DIR  - path to ESP-IDF. This firmware needs the v5.4.x line (see the
                   README); a 6.x tree is detected and rejected up front because its
                   mbedTLS 4 / TF-PSA-Crypto dropped the DES/3DES API that
                   components/nfc uses. Set ESP_IDF_ALLOW_UNSUPPORTED=1 to bypass.
    ESPPORT      - serial port (default: COM14)
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

# ESP-IDF trees to use, in order, when ESP_IDF_DIR is not set. This firmware is
# built against the 5.4.x line (see README "Prerequisites" and the CI workflow).
DEFAULT_ESP_IDF_DIRS = (
    (
        
        r"G:\.hw\ESP32\Flipper-Zero-ESP32-Port-main\Flipper-Zero-ESP32-Port-main\esp-idf-v5.4.1",
    )
    if sys.platform == "win32"
    else (str(Path.home() / "esp" / "esp-idf"),)
)

# Major version of the supported ESP-IDF line. ESP-IDF 6.x ships mbedTLS 4 /
# TF-PSA-Crypto, which removed the DES/3DES API (mbedtls/des.h, mbedtls_des3_*)
# used by components/nfc and rejects CONFIG_MBEDTLS_DES_C outright:
#   tf_psa_crypto_config_check_user.h:153: #error "MBEDTLS_DES_C is not a valid
#   configuration option."
# Building against 6.x therefore dies ~600 objects in. Detect it here instead.
SUPPORTED_IDF_MAJOR = 5
DEFAULT_PORT = "COM14" if sys.platform == "win32" else "/dev/ttyUSB0"
DEFAULT_DURATION = 8.0

# Mirrors build.sh board mapping.
BOARDS = {
    "t_embed":           ("lilygo_t_embed_cc1101", "esp32s3", "build_t_embed"),
    "esp32s3":           ("esp32s3_generic",       "esp32s3", "build_s3"),
    "waveshare_c6":      ("waveshare_c6_1.9",      "esp32c6", "build_waveshare_c6"),
    "waveshare_c6_1.9":  ("waveshare_c6_1.9",      "esp32c6", "build_waveshare_c6"),
    "waveshare_c6_1.47": ("waveshare_c6_1.47",     "esp32c6", "build_waveshare_c6_1.47"),
    "thormini":          ("thormini",              "esp32s3", "build_thormini"),
    "freenove_s3_display": ("freenove_s3_display", "esp32s3", "build_freenove"),
}

REPO_ROOT = Path(__file__).resolve().parent


def _board_cmake_args(flipper_board: str, build_dir: str) -> str:
    args = f"-B {build_dir} -DFLIPPER_BOARD={flipper_board}"
    board_defaults = REPO_ROOT / f"sdkconfig.defaults.{flipper_board}"
    if board_defaults.exists():
        args += f' -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.defaults.{flipper_board}"'
    return args


def _idf_version(idf_dir: Path):
    """Return (major, minor, patch) from tools/cmake/version.cmake, or None."""
    version_file = idf_dir / "tools" / "cmake" / "version.cmake"
    try:
        text = version_file.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None

    def grab(component: str) -> int:
        match = re.search(rf"set\(\s*{component}\s+(\d+)\s*\)", text)
        return int(match.group(1)) if match else 0

    return (
        grab("IDF_VERSION_MAJOR"),
        grab("IDF_VERSION_MINOR"),
        grab("IDF_VERSION_PATCH"),
    )


def _check_idf_version(idf_dir: Path) -> None:
    """Reject ESP-IDF lines this firmware cannot build against (6.x/mbedTLS 4)."""
    version = _idf_version(idf_dir)
    if version is None or version[0] == SUPPORTED_IDF_MAJOR:
        return

    version_str = ".".join(str(part) for part in version)
    if os.environ.get("ESP_IDF_ALLOW_UNSUPPORTED"):
        print(f"[warn] ESP-IDF {version_str} is not supported; continuing anyway "
              f"(ESP_IDF_ALLOW_UNSUPPORTED is set).")
        return

    sys.exit(
        f"ESP-IDF {version_str} at '{idf_dir}' cannot build this firmware.\n"
        "ESP-IDF 6.x ships mbedTLS 4 / TF-PSA-Crypto, which removed DES/3DES\n"
        "(mbedtls/des.h, mbedtls_des3_*) — required by components/nfc — and rejects\n"
        "CONFIG_MBEDTLS_DES_C with:\n"
        '    #error "MBEDTLS_DES_C is not a valid configuration option."\n'
        "\n"
        "The supported ESP-IDF v5.4.1 tree lives at:\n"
        "    G:\\.hw\\ESP32\\Flipper-Zero-ESP32-Port-main\\Flipper-Zero-ESP32-Port-main\\"
        "esp-idf-v5.4.1\n"
        "(auto-detected; point ESP_IDF_DIR there explicitly if you moved it)\n"
        "\n"
        "Set ESP_IDF_ALLOW_UNSUPPORTED=1 to attempt it anyway.")


def get_esp_idf_dir() -> Path:
    env_dir = os.environ.get("ESP_IDF_DIR")
    if env_dir:
        p = Path(env_dir)
        if not p.exists():
            sys.exit(f"ESP_IDF_DIR '{p}' does not exist.")
    else:
        found = next(
            (Path(candidate) for candidate in DEFAULT_ESP_IDF_DIRS
             if Path(candidate).exists()),
            None)
        if found is None:
            sys.exit(
                "No ESP-IDF installation found. This firmware requires ESP-IDF "
                "v5.4.1 (see README). Expected at:\n"
                "    G:\\.hw\\ESP32\\Flipper-Zero-ESP32-Port-main\\Flipper-Zero-ESP32-Port-main\\"
                "esp-idf-v5.4.1\n"
                "Or set ESP_IDF_DIR to the tree's path.")
        p = found

    _check_idf_version(p)
    return p


def get_port(arg_port):
    return arg_port or os.environ.get("ESPPORT", DEFAULT_PORT)


def env_for_idf(extra=None):
    env = os.environ.copy()
    env.pop("MSYSTEM", None)  # Git Bash detection breaks export.bat
    if extra:
        env.update(extra)
    return env


def run_with_idf_env(esp_idf_dir: Path, args: str, extra_env=None) -> int:
    if sys.platform == "win32":
        cmd = f'call "{esp_idf_dir}\\export.bat" && idf.py {args}'
        return subprocess.run(cmd, shell=True, env=env_for_idf(extra_env), cwd=str(REPO_ROOT)).returncode
    else:
        cmd = f'. "{esp_idf_dir}/export.sh" && idf.py {args}'
        return subprocess.run(cmd, shell=True, executable="/bin/bash", env=env_for_idf(extra_env), cwd=str(REPO_ROOT)).returncode


def cmd_setup(args):
    esp_idf_dir = get_esp_idf_dir()
    idf_tools = esp_idf_dir / "tools" / "idf_tools.py"
    if not idf_tools.exists():
        sys.exit(f"{idf_tools} not found.")
    # Match _winbuild_step1.bat: unset MSYSTEM, set IDF_PATH so idf_tools resolves
    # python_requirements.txt and friends from the right ESP-IDF tree.
    env = env_for_idf({"IDF_PATH": str(esp_idf_dir)})
    return subprocess.run(
        [sys.executable, str(idf_tools), "install-python-env"], env=env).returncode


def cmd_check(args):
    return run_with_idf_env(get_esp_idf_dir(), "--version")


def cmd_build(args):
    flipper_board, target, build_dir = BOARDS[args.board]
    esp_idf_dir = get_esp_idf_dir()
    _purge_stale_sdkconfig(target, build_dir, esp_idf_dir)
    common = _board_cmake_args(flipper_board, build_dir)
    # FLIPPER_BOARD must also be in the env: fam_config.py reads it via
    # os.environ to filter board-incompatible apps (e.g. NFC/IR on Waveshare C6).
    extra = {"FLIPPER_BOARD": flipper_board}
    rc = run_with_idf_env(esp_idf_dir, f"{common} set-target {target}", extra)
    if rc != 0:
        return rc
    return run_with_idf_env(esp_idf_dir, f"{common} reconfigure build", extra)


def cmd_flash(args):
    flipper_board, _, build_dir = BOARDS[args.board]
    port = get_port(args.port)
    common = _board_cmake_args(flipper_board, build_dir)
    return run_with_idf_env(
        get_esp_idf_dir(),
        f"{common} -p {port} flash",
        {"FLIPPER_BOARD": flipper_board})


def _open_serial_clean(port, timeout_s=5.0):
    # Pre-pin DTR/RTS LOW before open so Windows' default assert-on-open
    # doesn't accidentally drive the chip into download mode. Retry through
    # USB re-enumeration windows.
    try:
        import serial
    except ImportError:
        sys.exit("pyserial not installed. Run: pip install pyserial")
    deadline = time.time() + timeout_s
    last_err = None
    while time.time() < deadline:
        try:
            s = serial.Serial()
            s.port = port
            s.baudrate = 115200
            s.timeout = 1
            s.dtr = False
            s.rts = False
            s.open()
            return s
        except serial.SerialException as e:
            last_err = e
            time.sleep(0.3)
    sys.exit(f"Could not open {port}: {last_err}")


def cmd_monitor(args):
    port = get_port(args.port)
    ser = _open_serial_clean(port)
    if args.reset:
        # DTR=False keeps IO0 high (normal-boot strap); RTS pulse asserts/releases EN.
        # Only works on USB-UART bridges, not on native USB-Serial/JTAG.
        ser.dtr = False
        ser.rts = True
        time.sleep(0.1)
        ser.rts = False
    start = time.time()
    try:
        while time.time() - start < args.duration:
            data = ser.read(4096)
            if data:
                sys.stdout.buffer.write(data)
                sys.stdout.buffer.flush()
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()
    return 0


def cmd_all(args):
    rc = cmd_build(args)
    if rc != 0:
        return rc
    rc = cmd_flash(args)
    if rc != 0:
        return rc
    return cmd_monitor(args)


def _sdkconfig_target(path: Path):
    """Return CONFIG_IDF_TARGET="..." value from a sdkconfig file, or None."""
    try:
        text = path.read_text(errors='ignore')
    except OSError:
        return None
    m = re.search(r'^CONFIG_IDF_TARGET="([^"]+)"', text, re.MULTILINE)
    return m.group(1) if m else None


def _purge_stale_sdkconfig(target: str, build_dir: str, idf_dir: Path = None):
    """Mirror build.sh: delete root sdkconfig and BUILD_DIR/sdkconfig if their
    cached CONFIG_IDF_TARGET doesn't match the target we're about to build.
    Without this, switching boards (esp32s3 → esp32c6) leaves a contaminated
    cmake cache and the next build fails with 'sdkconfig was generated for
    target X, but CMakeCache.txt contains Y'.

    If idf_dir is given, also drop the build dir when it was generated against a
    *different ESP-IDF tree* (CMakeCache.txt pins IDF_PATH). Reusing a cache from
    another IDF version — e.g. after moving from a 6.0.1 tree to the required
    5.4.1 one — fails deep inside configure with hard-to-read errors.
    """
    for p in (REPO_ROOT / "sdkconfig", REPO_ROOT / build_dir / "sdkconfig"):
        if not p.exists():
            continue
        cached = _sdkconfig_target(p)
        if cached and cached != target:
            print(f"[cross-build] {p.relative_to(REPO_ROOT)} is for {cached!r}, "
                  f"removing for {target!r}")
            p.unlink()

    if idf_dir is None:
        return
    cache = REPO_ROOT / build_dir / "CMakeCache.txt"
    if not cache.exists():
        return
    try:
        text = cache.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return
    match = re.search(r"^IDF_PATH:PATH=(.+)$", text, re.MULTILINE)
    if not match:
        return
    try:
        cached_idf = Path(match.group(1).strip())
        same = cached_idf.resolve() == idf_dir.resolve()
    except OSError:
        return
    if not same:
        print(f"[winbuild] {build_dir} was generated against {cached_idf}, not "
              f"{idf_dir} — removing the build dir (it cannot be reused across "
              f"ESP-IDF versions)")
        shutil.rmtree(REPO_ROOT / build_dir, ignore_errors=True)


def cmd_cross_build(args):
    """Build firmware for every supported board in sequence. Verifies that
    a change doesn't break boards the developer can't physically test.

    Use --boards to limit the set. Builds are sequential — running two
    ESP-IDF builds in parallel against the same source tree contaminates
    the shared root sdkconfig and breaks both builds.
    """
    esp_idf_dir = get_esp_idf_dir()
    default_boards = ["t_embed", "esp32s3", "waveshare_c6_1.9", "waveshare_c6_1.47", "freenove_s3_display"]
    boards_to_build = args.boards if args.boards else default_boards

    print(f"[cross-build] Building {len(boards_to_build)} board(s): "
          f"{', '.join(boards_to_build)}")

    results = {}
    for board in boards_to_build:
        if board not in BOARDS:
            print(f"\n[cross-build] Unknown board {board!r}, skipping "
                  f"(known: {', '.join(BOARDS.keys())})")
            results[board] = "unknown"
            continue

        flipper_board, target, build_dir = BOARDS[board]
        print(f"\n=== {board} ({target}, FLIPPER_BOARD={flipper_board}) ===")

        _purge_stale_sdkconfig(target, build_dir, esp_idf_dir)

        common = _board_cmake_args(flipper_board, build_dir)
        extra = {"FLIPPER_BOARD": flipper_board}

        rc = run_with_idf_env(esp_idf_dir, f"{common} set-target {target}", extra)
        if rc != 0:
            results[board] = f"set-target failed (rc={rc})"
            continue

        rc = run_with_idf_env(esp_idf_dir, f"{common} reconfigure build", extra)
        results[board] = "OK" if rc == 0 else f"build failed (rc={rc})"

    print("\n=== cross-build summary ===")
    failures = 0
    for board, status in results.items():
        # ASCII-only markers — Windows cmd.exe defaults to cp1252 and
        # crashes on Unicode glyphs in print().
        marker = "[OK]  " if status == "OK" else "[FAIL]"
        print(f"  {marker} {board}: {status}")
        if status != "OK":
            failures += 1

    if failures:
        print(f"\n[cross-build] {failures} board(s) failed.")
    else:
        print(f"\n[cross-build] All {len(results)} board(s) built successfully.")

    return 1 if failures else 0


def build_parser():
    p = argparse.ArgumentParser(
        prog="winbuild.py",
        description="Windows build/flash/monitor helper for Flipper-Zero-ESP32-Port.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=(
            "Boards: " + ", ".join(BOARDS.keys()) + "\n"
            "Defaults: board=t_embed, port=$ESPPORT or COM14, duration=8s.\n"
            "Override ESP-IDF location via ESP_IDF_DIR env var.\n"
            "monitor does not reset by default; pass --reset on USB-UART bridges, or use\n"
            "`flash` (or `all`) to capture boot logs (flash performs a real hard reset)."))
    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("setup", help="Install ESP-IDF python env (one-time)."
                   ).set_defaults(func=cmd_setup)
    sub.add_parser("check", help="Verify env activation + idf.py --version."
                   ).set_defaults(func=cmd_check)

    pb = sub.add_parser("build", help="Build firmware.")
    pb.add_argument("--board", choices=BOARDS, default="t_embed")
    pb.set_defaults(func=cmd_build)

    pf = sub.add_parser("flash", help="Flash firmware over USB.")
    pf.add_argument("--board", choices=BOARDS, default="t_embed")
    pf.add_argument("--port", default=None, help="Serial port (default: $ESPPORT or COM14)")
    pf.set_defaults(func=cmd_flash)

    pm = sub.add_parser("monitor", help="Stream serial output for N seconds.")
    pm.add_argument("--port", default=None, help="Serial port (default: $ESPPORT or COM14)")
    pm.add_argument("--duration", type=float, default=DEFAULT_DURATION,
                    help=f"Capture seconds (default: {DEFAULT_DURATION})")
    pm.add_argument("--reset", action="store_true",
                    help="Pulse DTR/RTS for a hard reset on attach "
                         "(USB-UART bridges only -- not supported on "
                         "ESP32-S3 native USB-Serial/JTAG)")
    pm.set_defaults(func=cmd_monitor)

    pa = sub.add_parser("all", help="build + flash + monitor.")
    pa.add_argument("--board", choices=BOARDS, default="t_embed")
    pa.add_argument("--port", default=None)
    pa.add_argument("--duration", type=float, default=DEFAULT_DURATION)
    # `flash` already performs a real hard reset via the ROM bootloader,
    # so the follow-up monitor never needs (and on USB-Serial/JTAG must not
    # attempt) its own reset pulse.
    pa.set_defaults(func=cmd_all, reset=False)

    pcb = sub.add_parser(
        "cross-build",
        help="Build for every supported board in sequence (cross-board "
             "compatibility check). Useful before opening a PR when the "
             "developer doesn't have all boards on hand to test.")
    pcb.add_argument(
        "--boards", nargs="*", choices=BOARDS, default=None,
        help=f"Subset of boards to build (default: all {len(BOARDS)}).")
    pcb.set_defaults(func=cmd_cross_build)

    return p


if __name__ == "__main__":
    args = build_parser().parse_args()
    sys.exit(args.func(args))
