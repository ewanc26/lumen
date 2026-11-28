# Contributing to Lumen

Thanks for helping bring Stream.place to the Wii U.

## Before you start

Read `docs/RESEARCH.md` and `docs/DEPENDENCIES.md`. They record what is verified, what is still unknown, and the exact Wolfram revision Lumen is built against.

## Workflow

1. Branch from `main`; do not commit directly to it.
2. Keep changes focused and buildable.
3. Run host tests (`make test`) and a Wii U cross-build where possible.
4. Say exactly where you verified the change: host, emulator, or real hardware. If you did not test playback on hardware, say so.
5. Open a PR; merge with a rebase merge after CI is green. Never force-push, squash, or merge `main` into a PR branch.

## Code expectations

- C following the repository `.clang-format`.
- Use Wolfram's public APIs for networking, TLS, JSON helpers and status codes; do not reimplement them locally.
- Keep Stream.place protocol code isolated from UI and platform code.
- Use bounded buffers, explicit timeouts and graceful failure for every network operation.
- No secrets, no tokens in logs, no disabled certificate validation.
- No fake API responses in production code, and no claims that a feature works without evidence.

## Reporting issues

Include the Lumen version/commit, Wii U firmware or emulator version, what you expected, what happened, and logs from `sd:/wiiu/apps/lumen/lumen.log` if available. Redact tokens before sharing logs.

Lumen is unofficial and not endorsed by Nintendo or Stream.place.
