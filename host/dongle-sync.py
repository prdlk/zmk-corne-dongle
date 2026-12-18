#!/usr/bin/env python3
"""Push the time and current weather to the Corne dongle's OLED.

The dongle has no clock and no network, so the computer it's plugged into sends
both over a vendor HID interface (usage page 0xFFCD, usage 0x01) that takes
32-byte output reports; see config/boards/shields/dongle_display/widgets/host_sync.c.
This script sends the time every minute and the current weather from Open-Meteo
(no API key) every 15 minutes.

Linux reaches the dongle through hidraw with the standard library alone; macOS
and Windows go through the hidapi package. `--install` copies the script to a
per-user folder and starts it at every login (a systemd user service, a launchd
agent, or the Windows Run key) with the other options given next to it. On macOS
and Windows it gets its own virtualenv holding hidapi, so only Python 3.9+ is needed.
"""

import argparse
import glob
import json
import os
import plistlib
import shutil
import struct
import subprocess
import sys
import time
import urllib.parse
import urllib.request
from datetime import datetime
from pathlib import Path

# Ashburn, VA.
DEFAULT_LATITUDE = 39.0438
DEFAULT_LONGITUDE = -77.4874
DEFAULT_TIMEZONE = "America/New_York"

REPORT_SIZE = 32
MSG_TIME = 0x01
MSG_WEATHER = 0x02
USAGE_PAGE = 0xFFCD
USAGE = 0x01
# Usage Page (0xFFCD), Usage (0x01): the start of the dongle's report descriptor.
DESCRIPTOR_PREFIX = bytes([0x06, USAGE_PAGE & 0xFF, USAGE_PAGE >> 8, 0x09, USAGE])

WEATHER_URL = "https://api.open-meteo.com/v1/forecast"
WEATHER_INTERVAL_S = 15 * 60
WEATHER_RETRY_S = 60
# Stop resending a reading this old, so the dongle hides it instead of showing it as fresh.
WEATHER_MAX_AGE_S = 2 * 60 * 60
DEVICE_RETRY_S = 10

NAME = "dongle-sync"
LAUNCHD_LABEL = "com.prdlk.dongle-sync"
WINDOWS_RUN_KEY = r"Software\Microsoft\Windows\CurrentVersion\Run"
UDEV_RULE = Path("/etc/udev/rules.d/70-corne-dongle.rules")

if sys.platform == "win32":
    PLATFORM = "windows"
elif sys.platform == "darwin":
    PLATFORM = "macos"
else:
    PLATFORM = "linux"


def log(message):
    # Under pythonw (the Windows autostart) there is no stderr, and print does nothing.
    print(message, file=sys.stderr, flush=True)


class HidrawDevice:
    """Linux: the hidraw node whose report descriptor starts with the dongle's."""

    @staticmethod
    def find():
        for node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
            try:
                descriptor = Path(node, "device", "report_descriptor").read_bytes()
            except OSError:
                continue
            if descriptor.startswith(DESCRIPTOR_PREFIX):
                return "/dev/" + os.path.basename(node)
        return None

    def __init__(self, path):
        self.fd = os.open(path, os.O_WRONLY)

    def write(self, data):
        os.write(self.fd, data)

    def close(self):
        os.close(self.fd)


class HidapiDevice:
    """macOS and Windows: the HID collection with the dongle's usage, through hidapi."""

    @staticmethod
    def find():
        import hid

        for info in hid.enumerate():
            if info["usage_page"] == USAGE_PAGE and info["usage"] == USAGE:
                return info["path"]
        return None

    def __init__(self, path):
        import hid

        self.device = hid.device()
        self.device.open_path(path)

    def write(self, data):
        if self.device.write(data) < 0:
            raise OSError(self.device.error())

    def close(self):
        self.device.close()


def report(payload):
    # Report ID first; 0 means the device uses none.
    return b"\x00" + payload.ljust(REPORT_SIZE, b"\x00")


def time_report(now, zone):
    offset = datetime.fromtimestamp(now, zone).utcoffset()
    return report(struct.pack("<BIh", MSG_TIME, int(now), int(offset.total_seconds() // 60)))


def weather_report(temperature, unit, code):
    return report(struct.pack("<BhcB", MSG_WEATHER, round(temperature), unit.encode(), code))


def fetch_weather(latitude, longitude, unit):
    query = urllib.parse.urlencode({
        "latitude": latitude,
        "longitude": longitude,
        "current": "temperature_2m,weather_code",
        "temperature_unit": "celsius" if unit == "C" else "fahrenheit",
    })
    with urllib.request.urlopen(f"{WEATHER_URL}?{query}", timeout=15) as response:
        current = json.load(response)["current"]
    return current["temperature_2m"], int(current["weather_code"])


def run(args):
    if PLATFORM == "linux":
        device_type = HidrawDevice
    else:
        try:
            import hid  # noqa: F401
        except ImportError:
            log("dongle-sync needs hidapi here: python3 -m pip install hidapi, or use --install")
            return 1
        device_type = HidapiDevice

    try:
        from zoneinfo import ZoneInfo

        zone = ZoneInfo(args.timezone)
    except Exception as error:  # ZoneInfoNotFoundError, or no tzdata on Windows
        log(f"unknown time zone {args.timezone!r}: {error} (on Windows: pip install tzdata)")
        return 1

    unit = "C" if args.celsius else "F"
    weather = None
    weather_fetched_at = float("-inf")
    next_fetch_at = float("-inf")
    device = None

    while True:
        if time.monotonic() >= next_fetch_at:
            try:
                temperature, code = fetch_weather(args.latitude, args.longitude, unit)
                weather = weather_report(temperature, unit, code)
                weather_fetched_at = time.monotonic()
                next_fetch_at = weather_fetched_at + WEATHER_INTERVAL_S
                log(f"weather: {temperature}°{unit}, code {code}")
            except (OSError, ValueError, KeyError) as error:
                log(f"weather fetch failed: {error}")
                next_fetch_at = time.monotonic() + WEATHER_RETRY_S
        if time.monotonic() - weather_fetched_at > WEATHER_MAX_AGE_S:
            weather = None

        if device is None:
            path = device_type.find()
            if path is not None:
                try:
                    device = device_type(path)
                    log(f"connected to {os.fsdecode(path)}")
                except OSError as error:
                    hint = " (is the udev rule installed?)" if PLATFORM == "linux" else ""
                    log(f"cannot open {os.fsdecode(path)}: {error}{hint}")

        if device is not None:
            try:
                device.write(time_report(time.time(), zone))
                if weather is not None:
                    device.write(weather)
            except OSError as error:
                log(f"dongle went away: {error}")
                device.close()
                device = None

        if args.once:
            return 0 if device is not None else 1
        time.sleep(60 if device is not None else DEVICE_RETRY_S)


# ---- Starting at login ----

def app_dir():
    if PLATFORM == "windows":
        return Path(os.environ["LOCALAPPDATA"], NAME)
    if PLATFORM == "macos":
        return Path.home() / "Library" / "Application Support" / NAME
    return Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share", NAME)


def systemd_unit_path():
    config = os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config"
    return Path(config, "systemd", "user", f"{NAME}.service")


def launchd_plist_path():
    return Path.home() / "Library" / "LaunchAgents" / f"{LAUNCHD_LABEL}.plist"


def launchd_domain():
    return f"gui/{os.getuid()}"


def stop_service():
    """Stops a copy started by an earlier --install, so its files can be replaced."""
    if PLATFORM == "linux":
        subprocess.run(["systemctl", "--user", "stop", f"{NAME}.service"],
                       stderr=subprocess.DEVNULL, check=False)
    elif PLATFORM == "macos":
        subprocess.run(["launchctl", "bootout", f"{launchd_domain()}/{LAUNCHD_LABEL}"],
                       stderr=subprocess.DEVNULL, check=False)
    else:
        # The venv's pythonw.exe and the base interpreter it starts both carry the script path.
        script = str(app_dir() / f"{NAME}.py").replace("'", "''")
        subprocess.run([
            "powershell", "-NoProfile", "-NonInteractive", "-Command",
            "Get-CimInstance Win32_Process -Filter \"Name = 'pythonw.exe'\""
            f" | Where-Object {{ $_.CommandLine -like '*{script}*' }}"
            " | Invoke-CimMethod -MethodName Terminate | Out-Null",
        ], check=False)


def install_files():
    """Copies the script into app_dir() and returns the command line the service runs."""
    directory = app_dir()
    directory.mkdir(parents=True, exist_ok=True)
    script = directory / f"{NAME}.py"
    if Path(__file__).resolve() != script.resolve():
        shutil.copyfile(__file__, script)

    if PLATFORM == "linux":
        return [sys.executable, str(script)]

    venv = directory / "venv"
    subprocess.run([sys.executable, "-m", "venv", str(venv)], check=True)
    if PLATFORM == "windows":
        python, service_python = venv / "Scripts" / "python.exe", venv / "Scripts" / "pythonw.exe"
        packages = ["hidapi", "tzdata"]  # Windows has no system time zone database
    else:
        python = service_python = venv / "bin" / "python3"
        packages = ["hidapi"]
    subprocess.run([str(python), "-m", "pip", "install", "--quiet", "--upgrade", *packages],
                   check=True)
    return [str(service_python), str(script)]


def systemd_quote(arg):
    escaped = arg.replace("\\", "\\\\").replace('"', '\\"').replace("%", "%%").replace("$", "$$")
    return f'"{escaped}"'


def register_service(command):
    """Writes the login item for `command` and starts it now."""
    if PLATFORM == "linux":
        unit = systemd_unit_path()
        unit.parent.mkdir(parents=True, exist_ok=True)
        unit.write_text(
            "[Unit]\n"
            "Description=Push the time and weather to the Corne dongle display\n\n"
            "[Service]\n"
            f"ExecStart={' '.join(systemd_quote(arg) for arg in command)}\n"
            "Restart=on-failure\n"
            "RestartSec=10\n\n"
            "[Install]\n"
            "WantedBy=default.target\n"
        )
        subprocess.run(["systemctl", "--user", "daemon-reload"], check=True)
        subprocess.run(["systemctl", "--user", "enable", "--now", f"{NAME}.service"], check=True)
        log(f"installed {unit}; logs: journalctl --user -u {NAME}")
        if not UDEV_RULE.exists():
            log(f"without root, the dongle also needs the udev rule: sudo install -Dm644 "
                f"host/70-corne-dongle.rules {UDEV_RULE}, then replug the dongle")
    elif PLATFORM == "macos":
        plist = launchd_plist_path()
        log_file = Path.home() / "Library" / "Logs" / f"{NAME}.log"
        plist.parent.mkdir(parents=True, exist_ok=True)
        log_file.parent.mkdir(parents=True, exist_ok=True)
        with plist.open("wb") as file:
            plistlib.dump({
                "Label": LAUNCHD_LABEL,
                "ProgramArguments": command,
                "RunAtLoad": True,
                "KeepAlive": True,
                "StandardOutPath": str(log_file),
                "StandardErrorPath": str(log_file),
            }, file)
        subprocess.run(["launchctl", "bootstrap", launchd_domain(), str(plist)], check=True)
        log(f"installed {plist}; logs: {log_file}")
    else:
        import winreg

        with winreg.CreateKey(winreg.HKEY_CURRENT_USER, WINDOWS_RUN_KEY) as key:
            winreg.SetValueEx(key, NAME, 0, winreg.REG_SZ, subprocess.list2cmdline(command))
        subprocess.Popen(command, close_fds=True,
                         creationflags=subprocess.DETACHED_PROCESS
                         | subprocess.CREATE_NEW_PROCESS_GROUP)
        log(f"installed HKCU\\{WINDOWS_RUN_KEY}\\{NAME}; running in the background")


def install(args):
    options = ["--latitude", str(args.latitude), "--longitude", str(args.longitude),
               "--timezone", args.timezone]
    if args.celsius:
        options.append("--celsius")
    stop_service()
    register_service(install_files() + options)
    return 0


def uninstall():
    stop_service()
    if PLATFORM == "linux":
        subprocess.run(["systemctl", "--user", "disable", f"{NAME}.service"],
                       stderr=subprocess.DEVNULL, check=False)
        systemd_unit_path().unlink(missing_ok=True)
        subprocess.run(["systemctl", "--user", "daemon-reload"], check=False)
    elif PLATFORM == "macos":
        launchd_plist_path().unlink(missing_ok=True)
    else:
        import winreg

        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, WINDOWS_RUN_KEY, 0,
                                winreg.KEY_SET_VALUE) as key:
                winreg.DeleteValue(key, NAME)
        except FileNotFoundError:
            pass
    shutil.rmtree(app_dir(), ignore_errors=True)
    log("uninstalled")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--latitude", type=float, default=DEFAULT_LATITUDE)
    parser.add_argument("--longitude", type=float, default=DEFAULT_LONGITUDE)
    parser.add_argument("--timezone", default=DEFAULT_TIMEZONE,
                        help="IANA zone for the clock (default: %(default)s)")
    parser.add_argument("--celsius", action="store_true", help="show °C instead of °F")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--once", action="store_true", help="send once and exit")
    action.add_argument("--install", action="store_true",
                        help="run in the background at every login, with the options above")
    action.add_argument("--uninstall", action="store_true",
                        help="stop it and remove what --install set up")
    args = parser.parse_args()

    if args.install:
        return install(args)
    if args.uninstall:
        return uninstall()
    return run(args)


if __name__ == "__main__":
    sys.exit(main())
