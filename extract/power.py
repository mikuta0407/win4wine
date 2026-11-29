#!/usr/bin/env python3
"""The power component's files, shared by every shell's extractor.

Power management is one component across win4wine, not a feature of
any single shell: the Power Options applet (powercfg.cpl), the power
profile library (powrprof.dll) the applet reads the schemes through,
and the battery meter (batmeter.dll), which carries the applet's
battery page and the resources the XP shell's notification-area
battery icon is drawn from (xp-explorer/helpers/xptray.c reads its
icons and strings out of powercfg.cpl and batmeter.dll).

Each shell's extractor takes the files it stages from the names
here, so the set cannot drift apart between shells: the XP
extractor (extract.py) takes the applet and the battery meter as
tray resources, the Windows 2000 extractor (win2k.py) takes all
three as working system files. The component's other halves are
prefix/power.py (the registry data and the profile library's
native override, planted per shell) and wine patch 0196 (the
kernel power-policy levels powrprof's current-policy call reads,
inert unless a shell is in use).
"""

# The Power Options control panel applet.
APPLET = 'powercfg.cpl'
# The power profile library: scheme enumeration and reading.
# Wine's builtin is all stubs, so shells that run the applet
# stage the genuine file and override it native (prefix/power.py).
PROFILE = 'powrprof.dll'
PROFILE_STEM = 'powrprof'
# The battery meter: the applet's battery page, and the tray
# battery icon's resource source on the XP shell.
BATTERY = 'batmeter.dll'
BATTERY_STEM = 'batmeter'
