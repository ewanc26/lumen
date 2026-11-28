#!/usr/bin/env python3
"""Fail when the bundled CA file has not been refreshed within the cadence.

The bundle is the only trust store shipped in the WUHB. Certificate expiry is
checked by check_cacert_expiry.py; this check enforces the refresh cadence for
the bundle itself, using the UTC date written by tools/update-cacert.sh.

Usage: check_cacert_cadence.py [STAMP] [--days N]
"""
import datetime
import sys

DEFAULT_PATH = "romfs/cacert.refreshed"
MAX_DAYS = 180


def main(argv):
    days = MAX_DAYS
    args = list(argv[1:])
    if "--days" in args:
        i = args.index("--days")
        if i + 1 >= len(args):
            print("cacert: --days needs a value", file=sys.stderr)
            return 2
        try:
            days = int(args[i + 1])
        except ValueError:
            print("cacert: --days needs an integer", file=sys.stderr)
            return 2
        del args[i:i + 2]
    path = args[0] if args else DEFAULT_PATH
    if len(args) > 1:
        print("cacert: expected at most one stamp path", file=sys.stderr)
        return 2

    try:
        with open(path, encoding="ascii") as f:
            refreshed = datetime.date.fromisoformat(f.read().strip())
    except (OSError, ValueError) as exc:
        print(f"cacert: cannot read refresh date from {path}: {exc}", file=sys.stderr)
        return 1

    today = datetime.datetime.now(datetime.timezone.utc).date()
    age = (today - refreshed).days
    if age < 0:
        print(f"cacert: refresh date {refreshed} is in the future", file=sys.stderr)
        return 1
    if age > days:
        print(f"cacert: bundle last refreshed {refreshed} ({age} days ago); "
              f"refresh it within {days} days with 'make cacert'", file=sys.stderr)
        return 1
    print(f"cacert: refreshed {refreshed} ({age} days ago), within {days} days")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
