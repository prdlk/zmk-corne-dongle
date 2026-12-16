#!/usr/bin/env python3
"""Push the time and current weather to the Corne dongle's OLED.

The dongle firmware exposes a vendor HID interface (usage page 0xFF60, usage
0x61) that takes 32-byte output reports; see
config/boards/shields/dongle_display/widgets/host_sync.c. This script finds it
through Linux hidraw, sends the local time every minute, and the current
weather from Open-Meteo (no API key) every 15 minutes. Standard library only.
"""

import argparse
import glob
import json
import os
import struct
import sys
import time
import urllib.parse
import urllib.request
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

# Ashburn, VA.
DEFAULT_LATITUDE = 39.0438
DEFAULT_LONGITUDE = -77.4874
DEFAULT_TIMEZONE = "America/New_York"

REPORT_SIZE = 32
MSG_TIME = 0x01
MSG_WEATHER = 0x02
# Usage Page (0xFF60), Usage (0x61): the start of the dongle's report descriptor.
DESCRIPTOR_PREFIX = bytes([0x06, 0x60, 0xFF, 0x09, 0x61])

WEATHER_URL = "https://api.open-meteo.com/v1/forecast"
WEATHER_INTERVAL_S = 15 * 60
WEATHER_RETRY_S = 60
# Stop resending a reading this old, so the dongle hides it instead of showing it as fresh.
WEATHER_MAX_AGE_S = 2 * 60 * 60
DEVICE_RETRY_S = 10


def log(message):
    print(message, file=sys.stderr, flush=True)


def find_device():
    """Path of the dongle's host sync hidraw node, or None."""
    for node in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        try:
            descriptor = Path(node, "device", "report_descriptor").read_bytes()
        except OSError:
            continue
        if descriptor.startswith(DESCRIPTOR_PREFIX):
            return "/dev/" + os.path.basename(node)
    return None


def report(payload):
    # hidraw wants the report ID first; 0 means the device uses none.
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


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--latitude", type=float, default=DEFAULT_LATITUDE)
    parser.add_argument("--longitude", type=float, default=DEFAULT_LONGITUDE)
    parser.add_argument("--timezone", default=DEFAULT_TIMEZONE,
                        help="IANA zone for the clock (default: %(default)s)")
    parser.add_argument("--celsius", action="store_true", help="show °C instead of °F")
    parser.add_argument("--once", action="store_true", help="send once and exit")
    args = parser.parse_args()

    zone = ZoneInfo(args.timezone)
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
            path = find_device()
            if path is not None:
                try:
                    device = os.open(path, os.O_WRONLY)
                    log(f"connected to {path}")
                except OSError as error:
                    log(f"cannot open {path}: {error} (is the udev rule installed?)")

        if device is not None:
            try:
                os.write(device, time_report(time.time(), zone))
                if weather is not None:
                    os.write(device, weather)
            except OSError as error:
                log(f"dongle went away: {error}")
                os.close(device)
                device = None

        if args.once:
            return 0 if device is not None else 1
        time.sleep(60 if device is not None else DEVICE_RETRY_S)


if __name__ == "__main__":
    sys.exit(main())
