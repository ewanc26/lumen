# Lumen agent guidelines

Lumen is an unofficial, community-developed Stream.place viewing client for the Nintendo Wii U. It is a viewer only: no broadcasting, uploading, or stream creation.

## Working rules

- Do not invent Stream.place endpoints or responses. Use documented, source-verified API surface only; record unknowns in `docs/RESEARCH.md`.
- Never present fixtures or mock data as live content. Host tests may use fixtures only when clearly labelled as such.
- State exactly what was verified and where: host, emulator, or real Wii U hardware. Never claim hardware testing that did not happen.
- Prefer working functionality over mockups. Keep the app buildable at every step.
- Use Wolfram through its public headers and pinned revision in `wolfram.ref`. Run `./tools/setup-wolfram.sh --check-only` before relying on it. Do not build against a dirty Wolfram checkout.
- Do not duplicate Wolfram's HTTP/TLS, JSON, image, validation, retry or error-status functionality inside Lumen.
- Module layout: Stream.place API in `src/api/`; playback in `src/playback/`; image fetching and caching in `src/net/`; screens in `src/ui/`; input in `src/input/`; settings and persistence in `src/storage/`; logging, paths and build info in `src/util/`. Keep these separate.
- Cobalt is a reference for Wii U architecture and conventions, not a runtime dependency. Do not copy large blocks of its implementation.
- Keep SDL2 owning ProcUI. Do not call `ProcUIInit`/`ProcUIProcessMessages`; do not double-initialise `nn::ac`.
- HTTPS verification stays enabled. Never set `CURLOPT_SSL_VERIFYPEER=0` or equivalent. Bundle and refresh CA certificates.
- Never store credentials in plaintext.
- Logging: use `LUMEN_LOGE`/`LUMEN_LOGW`/`LUMEN_LOGI` for lines that matter, and `LUMEN_LOGD` for debug detail. Never format a token, credential, `sid`, body or raw URL. Show URLs through `lumen_redact_url` (`src/util/redact.h`), and log lengths, counts and presence flags instead of values. `make test` runs `tests/check_log_redaction.py` and fails on violations. Length and count identifiers (`*_len`, `*_count`) are allowed.
- Keep allocations bounded and network requests limited; assume the Wii U has little RAM and slow storage.
- Do not advertise unsupported media formats. Describe the exact playback subset that is implemented and tested.
- Respect the independent identity: no Nintendo or Stream.place logos/branding assets, and no implication of endorsement.

## Repository conventions

- C source, Wolfram-style `wf_status` for errors crossing the Wolfram boundary; Lumen-owned statuses translate at the boundary.
- Semantic version tags; buildinfo from `git describe`.
- `.clang-format` from the developer's shared convention; host tests under `tests/`.
- `make test` runs the host unit tests, the log-redaction check, the CA-bundle expiry check (`tests/check_cacert_expiry.py`), the CA refresh-cadence check (`tests/check_cacert_cadence.py`), the packaging-rule check (`tests/check_packaging.py`) and the release-check script check (`tests/check_release_script.py`). It needs `python3`, `openssl`, `git` and `bash`, but no devkitPro. Do not weaken any of these checks to make a change pass; fix the code or refresh the bundle instead.
- Build incrementally: keep build directories and caches and rebuild only what changed. When a step fails, fix that step and resume; never restart the whole build for one failure. Where these guidelines ask for `make clean`, that still applies.
- Debug logging is on by default (`LUMEN_DEBUG_LOG=1`). Changing that flag needs `make clean`.
- Release tags are `vX.Y.Z` (optionally with a prerelease suffix). Run `tools/release-check.sh` before tagging: the tag must sit on `origin/main`, `CHANGELOG.md` must have a section for that version, and CI must be green on the tagged commit. Do not push a release tag to test the workflow.
- Shared repository files (issue and PR templates, labels, dependabot, logo under `docs/logo/`) follow the layout in `ewanc26/cobalt`. Keep them consistent with that layout when editing them.
- AGPL-3.0-only. Third-party fonts/assets must record their licences in `docs/DEPENDENCIES.md`.

Nothing goes straight to main: branch, PR, green CI, rebase merge. `main` is protected: pull requests are required, stale reviews are dismissed, linear history is required, and force pushes and deletions are blocked. Name the verification in the PR body: host, emulator or hardware.

Track unfinished work as issues, using the templates in `.github/ISSUE_TEMPLATE/`. Do not claim a feature works until `docs/TESTING.md` records a run in the stated environment.

## Allowed agents

Only **Claude** (Anthropic) and **Mistral** (Mistral AI) may be used as coding agents in this repository. This rule supersedes any earlier agent-attribution guidance in this file. This limit keeps the repository's contributor list clean: every agent credited in a commit trailer appears as a contributor. It governs commit metadata only, so outside contributors may use any tool, as long as their commits credit only the agents listed here.

- Agent-assisted commits must credit only one of those agents:
  - `Co-Authored-By: Claude <noreply@anthropic.com>`
  - `Co-Authored-By: Mistral Vibe <vibe@mistral.ai>`
- Allowed agent footers are `🤖 Generated with [Claude Code](https://claude.com/claude-code)` and `🤖 Generated with [Mistral Vibe](https://mistral.ai)`.
- Do not add `Co-Authored-By:` trailers, `Generated with` footers, author names, or committer identities for any other agent or AI tool.
- Do not credit another agent in commit metadata.
