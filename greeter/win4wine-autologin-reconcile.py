#!/usr/bin/env python3
"""Revalidate an existing autologin grant before LightDM starts."""
import pwd
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import win4wine_autologin


def main():
    try:
        with win4wine_autologin.locked():
            snippet = win4wine_autologin.current()
            if snippet is None or not win4wine_autologin.is_managed(snippet):
                return 0
            # Revoke before opening the prefix so even an interrupted check
            # cannot leave an unchecked grant in place.
            win4wine_autologin.apply(None)
            authorization = win4wine_autologin.authorization(snippet)
            if authorization is None:
                return 0
            user, uid, prefix = authorization
            account = pwd.getpwnam(user)
            if uid >= 1000 and uid == account.pw_uid and win4wine_autologin.check_account_prefix(
                    account, prefix, registry=True):
                win4wine_autologin.apply(snippet)
    except (OSError, KeyError, ValueError, win4wine_autologin.AutologinError) as error:
        print(f'win4wine-autologin: {error}', file=sys.stderr)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
