#!/usr/bin/env python3
"""Run tools/release-check.sh against a throwaway repository and a fake gh.

Nothing is tagged outside the temporary directory, and GitHub is not contacted.
"""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

SCRIPT = Path(__file__).resolve().parent.parent / "tools" / "release-check.sh"
NOTE = "CI status not checked"


def main():
    failures = []
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        repo = root / "repo"
        repo.mkdir()
        gh = root / "gh"
        gh.write_text('#!/bin/sh\nprintf \'%s\\n\' "$FAKE_CONCLUSION"\n')
        gh.chmod(0o755)
        # Inherited GIT_DIR and the like, as set inside a hook, would point these
        # commands at the real repository.
        env = dict(
            {k: v for k, v in os.environ.items() if not k.startswith("GIT_")},
            PATH=f"{root}{os.pathsep}{os.environ['PATH']}",
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_CONFIG_NOSYSTEM="1",
            GH_TOKEN="fake",
            GITHUB_REPOSITORY="example/example",
        )

        def git(*args):
            subprocess.run(
                ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *args],
                cwd=repo, env=env, check=True, capture_output=True,
            )

        git("init", "-q")
        (repo / "CHANGELOG.md").write_text("## [1.2.3]\n")
        git("add", "CHANGELOG.md")
        git("commit", "-qm", "fixture")
        git("update-ref", "refs/remotes/origin/main", "HEAD")
        git("tag", "v1.2.3")
        git("tag", "v1.2.4")

        def expect(name, args, conclusion, passes, note, says):
            run = subprocess.run(
                ["bash", str(SCRIPT), *args], cwd=repo, capture_output=True,
                text=True, env=dict(env, FAKE_CONCLUSION=conclusion),
            )
            output = run.stdout + run.stderr
            wrong = (run.returncode == 0) != passes or (NOTE in output) != note
            if wrong or says not in output:
                failures.append(f"{name}: exit {run.returncode}: {output.strip()}")

        expect("CI checked", ["v1.2.3"], "success", True, False, "passes")
        expect("offline", ["--offline", "v1.2.3"], "", True, True, "passes")
        expect("CI failed", ["v1.2.3"], "failure", False, False,
               "is 'failure', not success")
        expect("no CHANGELOG section", ["v1.2.4"], "success", False, False,
               "no section [1.2.4]")
        # Only the tagged commit's CHANGELOG counts, not the working tree's.
        (repo / "CHANGELOG.md").write_text("## [1.2.4]\n## [1.2.3]\n")
        expect("uncommitted section", ["v1.2.4"], "success", False, False,
               "no section [1.2.4]")
        # Nor a later commit's.
        git("commit", "-qam", "later section")
        git("update-ref", "refs/remotes/origin/main", "HEAD")
        expect("later commit's section", ["v1.2.4"], "success", False, False,
               "no section [1.2.4]")

    for failure in failures:
        print(f"FAIL release check: {failure}", file=sys.stderr)
    if not failures:
        print("release check script: all cases passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
