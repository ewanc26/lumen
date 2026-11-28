# Lumen agent guidelines

Lumen is an unofficial, community-developed Stream.place viewing client for the Nintendo Wii U. It is a viewer only: no broadcasting, uploading, or stream creation.

## Working rules

- Do not invent Stream.place endpoints or responses. Use documented, source-verified API surface only; record unknowns in `docs/RESEARCH.md`.
- Never present fixtures or mock data as live content. Host tests may use fixtures only when clearly labelled as such.
- State exactly what was verified and where: host, emulator, or real Wii U hardware. Never claim hardware testing that did not happen.
- Prefer working functionality over mockups. Keep the app buildable at every step.
- Use Wolfram through its public headers and pinned revision in `wolfram.ref`. Run `./tools/setup-wolfram.sh --check-only` before relying on it. Do not build against a dirty Wolfram checkout.
- Do not duplicate Wolfram's HTTP/TLS, JSON, image, validation, retry or error-status functionality inside Lumen.
- Stream.place-specific API logic belongs in `src/streamplace/`; playback in `src/media/`; UI, input and persistence remain separate.
- Cobalt is a reference for Wii U architecture and conventions, not a runtime dependency. Do not copy large blocks of its implementation.
- Keep SDL2 owning ProcUI. Do not call `ProcUIInit`/`ProcUIProcessMessages`; do not double-initialise `nn::ac`.
- HTTPS verification stays enabled. Never set `CURLOPT_SSL_VERIFYPEER=0` or equivalent. Bundle and refresh CA certificates.
- Never log bearer tokens, credentials or full signed URLs. Never store credentials in plaintext.
- Keep allocations bounded and network requests limited; assume the Wii U has little RAM and slow storage.
- Do not advertise unsupported media formats. Describe the exact playback subset that is implemented and tested.
- Respect the independent identity: no Nintendo or Stream.place logos/branding assets, and no implication of endorsement.

## Repository conventions

- C source, Wolfram-style `wf_status` for errors crossing the Wolfram boundary; Lumen-owned statuses translate at the boundary.
- Semantic version tags; buildinfo from `git describe`.
- `.clang-format` from the developer's shared convention; host tests under `tests/`.
- AGPL-3.0-only. Third-party fonts/assets must record their licences in `docs/DEPENDENCIES.md`.

Nothing goes straight to main: branch, PR, green CI, rebase merge.
