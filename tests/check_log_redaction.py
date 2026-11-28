#!/usr/bin/env python3
"""Fail if a LUMEN_LOG* call in src/ formats a secret-bearing value.

Playlist and segment URLs carry a `sid`, and an auth or session value must
never reach the log. This scans each log macro call, including calls that span
several lines, for identifiers that name those values. It is a guard against
regressions, not a proof that nothing leaks.

Usage: check_log_redaction.py SRC_DIR          check the tree
       check_log_redaction.py --selftest       check that bad calls are caught
"""
import os
import re
import sys

# Words that name secret-bearing values. An identifier is flagged when any of
# its underscore-separated parts is one of these, so `playlist_url` and `sid`
# are caught. Identifiers that are known to be safe are listed in ALLOWED.
SECRET_WORDS = {"url", "uri", "sid", "token", "bearer", "password", "secret",
                "auth", "cookie", "jwt", "body"}
ALLOWED = {"base_url", "nsid"}
# A length or count of a secret-bearing value is not the value itself, so
# `body_len` or `url_count` may be logged.
SIZE_WORDS = {"len", "length", "size", "count", "bytes"}
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
STRING = re.compile(r'"(?:\\.|[^"\\])*"')
CALL = re.compile(r"\bLUMEN_LOG[A-Z]*\s*\(")


def log_calls(text):
    """Yield (line_number, call_text) for each LUMEN_LOG* invocation."""
    for match in CALL.finditer(text):
        depth = 0
        end = None
        for i in range(match.end() - 1, len(text)):
            c = text[i]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
                if depth == 0:
                    end = i + 1
                    break
        if end is None:
            continue
        line = text.count("\n", 0, match.start()) + 1
        yield line, text[match.start():end]


def secret_identifier(args):
    """Return the first identifier in a log call's arguments that names a
    secret-bearing value, or None. String literals are ignored."""
    code = STRING.sub('""', args)
    for ident in IDENT.findall(code):
        if ident.lower() in ALLOWED:
            continue
        parts = ident.lower().split("_")
        if parts[-1] in SIZE_WORDS:
            continue
        if any(part in SECRET_WORDS for part in parts):
            return ident
    return None


def scan(root):
    failures = []
    for dirpath, _, files in os.walk(root):
        for name in files:
            if not name.endswith((".c", ".h")):
                continue
            path = os.path.join(dirpath, name)
            with open(path, encoding="utf-8", errors="replace") as f:
                text = f.read()
            for line, call in log_calls(text):
                # Only the arguments can leak values, so skip the macro name.
                args = call[call.index("(") + 1:]
                hit = secret_identifier(args)
                if hit:
                    failures.append(f"{path}:{line}: logs '{hit}': {call.splitlines()[0].strip()}")
    return failures


def selftest():
    bad = 'LUMEN_LOGI("playlist %s", playlist_url);'
    multi = 'LUMEN_LOGE("fetch failed\\n",\n    sid);'
    ok = 'LUMEN_LOGI("client ready for %s", base_url);'
    ok2 = 'LUMEN_LOGE("XRPC %s failed (%d)", nsid, (int) st);'
    assert [c for _, c in log_calls(bad)] == [bad.rstrip(";")]
    arg = lambda c: c[c.index("(") + 1:]
    assert secret_identifier(arg(list(log_calls(bad))[0][1])) == "playlist_url"
    assert secret_identifier(arg(list(log_calls(multi))[0][1])) == "sid", "multi-line call missed"
    assert secret_identifier(arg(list(log_calls(ok))[0][1])) is None, "base_url wrongly flagged"
    assert secret_identifier(arg(list(log_calls(ok2))[0][1])) is None, "nsid wrongly flagged"
    size = 'LUMEN_LOGD("%zu bytes", response.body_len)'
    assert secret_identifier(arg(list(log_calls(size))[0][1])) is None, "length flagged"
    prose = 'LUMEN_LOGW("fetch URL and token words in prose")'
    assert secret_identifier(arg(list(log_calls(prose))[0][1])) is None, "string literal flagged"
    print("log redaction selftest: ok")


def main(argv):
    if len(argv) == 2 and argv[1] == "--selftest":
        selftest()
        return 0
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    selftest()
    failures = scan(argv[1])
    for failure in failures:
        print(failure, file=sys.stderr)
    if failures:
        print(f"log redaction: {len(failures)} call(s) format a secret-bearing value", file=sys.stderr)
        return 1
    print("log redaction: no secret-bearing values in LUMEN_LOG calls")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
