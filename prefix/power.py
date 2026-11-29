"""The Win2k Power Options applet uses the profiles from the local setup INF."""

PROFILE_STEM = 'powrprof'


def install(reg):
    """Use the ISO's profile library for the staged 32-bit control panels."""
    for name in ('control.exe', 'rundll32.exe', 'w2k-explorer.exe'):
        key = r'HKCU\Software\Wine\AppDefaults' + '\\' + name + r'\DllOverrides'
        reg(key, PROFILE_STEM, 'native,builtin')
