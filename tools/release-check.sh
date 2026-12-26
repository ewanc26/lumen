#!/usr/bin/env bash
# Verify a release tag before it is published.
#
#   tools/release-check.sh vX.Y.Z           check the tag (needs GH_TOKEN for CI status)
#   tools/release-check.sh --offline vX.Y.Z check everything except CI status
#
# A tag passes only when all of these hold:
#   1. It is vX.Y.Z (with an optional -prerelease suffix).
#   2. Its commit is reachable from origin/main.
#   3. CHANGELOG.md at that commit has a section for X.Y.Z.
#   4. The "host tests + Wii U cross-build" check on that commit succeeded.
# --offline skips rule 4 and exists for local testing. The release workflow
# never passes it.
set -euo pipefail

CI_CHECK="host tests + Wii U cross-build"
offline=0
if [ "${1:-}" = "--offline" ]; then
   offline=1
   shift
fi
tag="${1:-}"
fail() { echo "release-check: $*" >&2; exit 1; }

[[ "$tag" =~ ^v([0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?)$ ]] || fail "'$tag' is not vX.Y.Z"
version="${BASH_REMATCH[1]}"

sha="$(git rev-parse "${tag}^{commit}" 2>/dev/null)" || fail "tag $tag not found"

git rev-parse --verify -q origin/main >/dev/null || fail "origin/main not fetched"
git merge-base --is-ancestor "$sha" origin/main || fail "$tag is not on origin/main"

# The tagged commit's CHANGELOG, not the working tree's. Read it whole first:
# with pipefail, grep -q closing a pipe early could look like a failure.
changelog="$(git show "$sha:CHANGELOG.md")" || fail "$tag has no CHANGELOG.md"
grep -Eq "^## \[${version//./\\.}\]" <<<"$changelog" || fail "CHANGELOG.md has no section [$version]"

if [ "$offline" -eq 0 ]; then
   [ -n "${GH_TOKEN:-}" ] || fail "GH_TOKEN is required to read CI status"
   repo="${GITHUB_REPOSITORY:?GITHUB_REPOSITORY is required}"
   conclusion="$(gh api "repos/$repo/commits/$sha/check-runs" --paginate \
      -q ".check_runs[] | select(.name == \"$CI_CHECK\") | .conclusion" | sort -u)"
   [ "$conclusion" = "success" ] || fail "CI check '$CI_CHECK' on $sha is '${conclusion:-missing}', not success"
fi

note=""
# Not ${offline:+...}: "0" is set and non-empty, so that always expanded.
[ "$offline" -eq 0 ] || note=" (offline: CI status not checked)"
echo "release-check: $tag ($sha) passes$note"
