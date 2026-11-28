#!/usr/bin/env python3
"""Fail if any certificate in the bundled CA file has expired or will expire
within the warning window.

The bundle is shipped in the WUHB and is the only trust store Lumen uses. A
certificate that lapses breaks HTTPS to every host it anchors, so this check
runs on every `make test`.

Usage: check_cacert_expiry.py [CACERT_PEM] [--days N]
"""
import datetime
import re
import subprocess
import sys

DEFAULT_PATH = "romfs/cacert.pem"
WARN_DAYS = 90
CERT = re.compile(r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", re.S)


def not_after(pem):
    out = subprocess.run(
        ["openssl", "x509", "-noout", "-enddate", "-subject"],
        input=pem.encode(), capture_output=True, check=True,
    ).stdout.decode()
    end_line = next(l for l in out.splitlines() if l.startswith("notAfter="))
    subject = next(l for l in out.splitlines() if l.startswith("subject="))
    end = datetime.datetime.strptime(end_line.split("=", 1)[1], "%b %d %H:%M:%S %Y %Z")
    return end.replace(tzinfo=datetime.timezone.utc), subject


def main(argv):
    days = WARN_DAYS
    args = [a for a in argv[1:]]
    if "--days" in args:
        i = args.index("--days")
        days = int(args[i + 1])
        del args[i:i + 2]
    path = args[0] if args else DEFAULT_PATH
    with open(path, encoding="ascii") as f:
        certs = CERT.findall(f.read())
    if not certs:
        print(f"cacert: no certificates found in {path}", file=sys.stderr)
        return 1
    now = datetime.datetime.now(datetime.timezone.utc)
    limit = now + datetime.timedelta(days=days)
    problems = []
    for pem in certs:
        end, subject = not_after(pem)
        if end <= limit:
            state = "expired" if end <= now else f"expires within {days} days"
            problems.append(f"{state}: {end.date()} {subject.strip()}")
    for p in problems:
        print(p, file=sys.stderr)
    if problems:
        print(f"cacert: {len(problems)} certificate(s) need attention in {path}", file=sys.stderr)
        return 1
    print(f"cacert: {len(certs)} certificates in {path}, none expired or expiring within {days} days")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
