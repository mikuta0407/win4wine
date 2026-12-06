#!/usr/bin/env python3
"""Apply a setting that a Windows settings dialog made to the Linux system.

  settings.py time SECONDS        set the clock (seconds since 1970, UTC)
  settings.py timezone KEY        set the time zone, by its Windows key name

The session's Wine runs it (WIN4WINE_SETTINGS names it; Wine patch 0213)
when a program sets the time (SetLocalTime, SetSystemTime) or the time zone
(SetTimeZoneInformation, SetDynamicTimeZoneInformation), as Date and Time
Properties does. systemd-timedated makes the change; polkit asks for an
administrator's password where the system wants one, through the session's
agent (session/polkit-agent.c). Exit status 0 when the change was made.

The clock is not set while the system synchronizes it with network time
servers: timedated refuses, as it would undo the change.
"""
import subprocess
import sys

from windows_zones import ZONES

# XP's zones that later Windows renamed or merged.
LEGACY = {
    'Mexico Standard Time': 'America/Mexico_City',
    'Mexico Standard Time 2': 'America/Chihuahua',
    'Mid-Atlantic Standard Time': 'Etc/GMT+2',
}
# CLDR keeps the zones' first names; tzdata has them only as links, which
# Debian moved to tzdata-legacy.
RENAMED = {
    'America/Indianapolis': 'America/Indiana/Indianapolis',
    'America/Buenos_Aires': 'America/Argentina/Buenos_Aires',
    'America/Godthab': 'America/Nuuk',
    'Europe/Kiev': 'Europe/Kyiv',
    'Asia/Calcutta': 'Asia/Kolkata',
    'Asia/Katmandu': 'Asia/Kathmandu',
    'Asia/Rangoon': 'Asia/Yangon',
}
TIMEDATE = ('org.freedesktop.timedate1', '/org/freedesktop/timedate1', 'org.freedesktop.timedate1')


def log(text):
    print(f'settings: {text}', file=sys.stderr, flush=True)


def timedate(method, signature, *arguments):
    """Call timedated; polkit may ask for a password. Whether it worked."""
    done = subprocess.run(['busctl', 'call', '--allow-interactive-authorization=yes', '--timeout=120',
                           *TIMEDATE, method, signature, *map(str, arguments)],
                          capture_output=True, text=True)
    if done.returncode:
        log(f'{method}: {done.stderr.strip()}')
    return done.returncode == 0


def set_time(seconds):
    return timedate('SetTime', 'xbb', round(float(seconds) * 1000000), 'false', 'true')


def set_timezone(key):
    zone = ZONES.get(key) or LEGACY.get(key)
    zone = RENAMED.get(zone, zone)
    if not zone:
        log(f'no Linux time zone for {key!r}')
        return False
    return timedate('SetTimezone', 'sb', zone, 'true')


def main(arguments):
    if len(arguments) == 2 and arguments[0] == 'time':
        return 0 if set_time(arguments[1]) else 1
    if len(arguments) == 2 and arguments[0] == 'timezone':
        return 0 if set_timezone(arguments[1]) else 1
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
