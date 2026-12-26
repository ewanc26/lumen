#!/usr/bin/env python3
"""Check the Makefile's packaging rules without a console toolchain.

wut is replaced by a one-rule stub and the build is taken as done, so this covers
when the WUHB is repacked and what `make bundle` accepts, not the packing.
"""
import os
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CERT = "-----BEGIN CERTIFICATE-----\nbody\n-----END CERTIFICATE-----\n"
OLD, MIDDLE, NEW = 1_000_000_000, 1_100_000_000, 1_200_000_000

failures = 0


def check(name, passed):
    global failures
    print(("ok   " if passed else "FAIL ") + "packaging: " + name)
    failures += not passed


def write(path, text, when=None):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    if when:
        os.utime(path, (when, when))


with tempfile.TemporaryDirectory() as scratch:
    top = Path(scratch).resolve()
    write(top / "dkp/wut/share/wut_rules", "%.wuhb: %.rpx\n\t@echo packed > $@\n")
    (top / "Makefile").symlink_to(ROOT / "Makefile")
    (top / "build").mkdir()
    wuhb = top / "lumen.wuhb"
    cacert = top / "romfs/cacert.pem"
    packaged = top / "dist/wiiu/apps/lumen.wuhb"
    seed = top / "dist/wiiu/apps/lumen/entropy.bin"

    env = {k: v for k, v in os.environ.items()
           if k not in ("MAKEFLAGS", "MFLAGS", "MAKELEVEL", "TOPDIR")}

    def make(where, *args):
        stubs = [f"DEVKITPRO={top}/dkp", f"DEVKITPPC={top}/dkp", "WOLFRAM_HEAD=x",
                 "WOLFRAM_PIN=x", "WOLFRAM_DIRTY=", "WOLFRAM_LIB=/dev/null",
                 "FFMPEG_HEAD=x", "FFMPEG_PIN=x", "FFMPEG_DIRTY=",
                 "FFMPEG_LIB=/dev/null"]
        return subprocess.run(
            ["make", "-C", str(where), "-f", str(top / "Makefile"), *stubs, *args],
            env=env, capture_output=True, text=True)

    def repack(content_time):
        write(top / "lumen.elf", "", OLD)
        write(top / "lumen.rpx", "", OLD)
        write(wuhb, "stale\n", MIDDLE)
        write(cacert, CERT, content_time)
        result = make(top / "build", f"TOPDIR={top}", f"OUTPUT={top}/lumen",
                      f"APP_CONTENT={top}/romfs", "OFILES=", str(wuhb))
        if result.returncode != 0:
            print(result.stderr)
            return None
        return wuhb.read_text()

    check("a newer file in romfs/ repacks the .wuhb", repack(NEW) == "packed\n")
    check("an older one leaves it alone", repack(OLD) == "stale\n")

    def bundle(*args):
        # `all` is taken as done unless the caller says otherwise.
        return make(top, *(args or ("-o", "all", "OFILES=")), "bundle")

    write(wuhb, "built\n")
    write(top / "lumen.rpx", "", OLD)
    write(cacert, CERT)
    check("bundle accepts a trust store", bundle().returncode == 0 and packaged.exists())
    seed_bytes = seed.read_bytes() if seed.exists() else None

    for label, content in (("an empty", ""), ("a certificate-free", "<html>\n"),
                           ("a missing", None)):
        write(cacert, CERT)
        bundle()
        check(f"setup before {label} store packages", packaged.exists())
        if content is None:
            cacert.unlink()
        else:
            write(cacert, content)
        result = bundle()
        check(f"bundle refuses {label} trust store", result.returncode != 0)
        check("  saying why", "no usable trust store" in result.stderr)
        check("  leaving no earlier package in dist/", not packaged.exists())
    check("the earlier package is kept under build/",
          (top / "build/lumen.wuhb.previous").exists())

    write(cacert, CERT)
    bundle()
    check("setup before a failed build packages", packaged.exists())
    (top / "src/util").mkdir(parents=True)
    result = bundle(f"OFILES={top}/absent.o")
    check("a build that fails is an error", result.returncode != 0)
    check("with no earlier package left in dist/", not packaged.exists())
    check("and the entropy seed untouched",
          seed_bytes is not None and seed.read_bytes() == seed_bytes)

    # An openssl that writes a few bytes and then fails must leave no seed, or
    # later runs would keep it.
    seed.unlink(missing_ok=True)
    write(top / "stub/openssl", "#!/bin/sh\nprintf abc\nexit 1\n")
    (top / "stub/openssl").chmod(0o755)
    path = env["PATH"]
    env["PATH"] = f"{top}/stub{os.pathsep}{path}"
    result = bundle()
    env["PATH"] = path
    check("a failed openssl rand is an error", result.returncode != 0)
    check("leaving no entropy seed", not seed.exists())
    check("and nothing else beside it", not list(seed.parent.iterdir()))
    check("or under build/", not (top / "build/entropy.bin.tmp").exists())
    check("and no package without a seed", not packaged.exists())
    # Nor is a short write that still exits 0 a seed.
    write(top / "stub/openssl", "#!/bin/sh\nprintf abc\n")
    env["PATH"] = f"{top}/stub{os.pathsep}{path}"
    result = bundle()
    env["PATH"] = path
    check("a short openssl rand is an error", result.returncode != 0)
    check("leaving no seed either", not seed.exists()
          and not (top / "build/entropy.bin.tmp").exists())
    check("and no package either", not packaged.exists())
    seed.unlink(missing_ok=True)
    check("the next bundle creates a 64-byte seed",
          bundle().returncode == 0 and seed.exists() and len(seed.read_bytes()) == 64)

    # A seed an earlier run left short is refused, not replaced or packaged.
    for label, content in (("an empty", b""), ("a 63-byte", b"x" * 63)):
        seed.write_bytes(content)
        result = bundle()
        check(f"bundle refuses {label} seed", result.returncode != 0)
        check("  saying to delete it", "entropy.bin" in result.stderr
              and "Delete it" in result.stderr)
        check("  leaving it as it was", seed.read_bytes() == content)
        check("  and no package in dist/", not packaged.exists())
    seed.unlink(missing_ok=True)
    seed.mkdir()
    result = bundle()
    check("bundle refuses a directory as the seed", result.returncode != 0)
    check("  putting nothing in it", not list(seed.iterdir()))
    check("  asking for it to be moved, not deleted",
          "move it" in result.stderr and "Delete it" not in result.stderr)
    check("  and no package in dist/", not packaged.exists())
    shutil.rmtree(seed)
    # A link to nowhere, such as to an unmounted volume, is left alone.
    seed.symlink_to(top / "elsewhere/entropy.bin")
    result = bundle()
    check("bundle refuses a dangling link as the seed", result.returncode != 0)
    check("  keeping the link", seed.is_symlink())
    check("  without asking for its removal",
          "move it" in result.stderr and "Delete it" not in result.stderr)
    check("  and no package in dist/", not packaged.exists())
    seed.unlink(missing_ok=True)
    # A seed that cannot be read may be fine, so it is not to be deleted.
    seed.write_bytes(b"z" * 64)
    seed.chmod(0)
    if not os.access(seed, os.R_OK):  # root can read it anyway
        result = bundle()
        check("bundle refuses an unreadable seed", result.returncode != 0)
        check("  asking for its permissions, not its removal",
              "permissions" in result.stderr and "Delete it" not in result.stderr)
        check("  and no package in dist/", not packaged.exists())
    seed.chmod(0o600)
    seed.unlink()
    # The app reads the first 64 bytes, so a longer seed still works.
    seed.write_bytes(b"y" * 100)
    check("a longer seed is kept",
          bundle().returncode == 0 and seed.read_bytes() == b"y" * 100
          and packaged.exists())

raise SystemExit(1 if failures else 0)
