# Backend plan: adopting Cobalt's patterns

Status: **draft for review.** Nothing here has been built or run. Every
statement comes from reading the code in `lumen` (`main` at `65aef6f`) and
`../cobalt` (`6ad16b9`, v0.23.0) on 2026-12-03. None of it has been verified on
the host, in the emulator, or on hardware.

## Scope

The goal is to restructure Lumen's backend along the lines of Cobalt's, written
fresh for Lumen. AGENTS.md treats Cobalt as a reference only, so this plan
describes patterns and cites where they live. It does not copy code.

**In scope (Cobalt "backend"):**

- `net/http.c`, `net/net.c`
- the worker, queue and poll parts of `atproto/session.c` and
  `session_internal.h`
- `cobalt_session_describe_failure`
- `util/threadprio.h`, `util/rng.c`, `util/entropy*.c`
- `cache/session_store.c`
- the loader half of `ui/imagecache.c`

**Out of scope:**

- Cobalt's Bluesky API and screens (`atproto/*` beyond the worker, `app/*`).
- Lumen's `playback/`. Cobalt has no counterpart; only the threading rules
  apply to it.

## Mapping

| # | Cobalt pattern (source) | Lumen today | Gap | Decision | Lumen module |
|---|---|---|---|---|---|
| 1 | Workers move off the render core and drop below the main thread's priority. `util/threadprio.h` says the main thread is on **core 1** and records a 6.9 s frame measured on hardware when a worker shared it. | `util/cpu_thread.h` assumes the main thread is on **CPU0**. It pins decode to CPU1 and API loads to CPU2, at priority 16 (`cpu_thread.c:16`). The core is logged at debug level only for workers (`cpu_thread.c:32`), never for the main thread. | The two assumptions contradict each other. If Cobalt is right, Lumen's decode worker shares the render core. | **Measure first** (step 1) | `src/util/` |
| 2 | A dedicated fetch client for media and image hosts, separate from the API client and never carrying credentials (`net/http.h`). Its state is reported as an enum plus a reason (`READY`, `NO_CA`, `NO_TLS_RNG`) for a diagnostics screen. | One `wf_xrpc_client` (`api/client.c:75`) serves XRPC, thumbnails (`:298`), segments and ranges (`:370`). It is shared by the loader, two image workers and the player thread. | Lumen holds no credentials, so the security argument is weaker. The real gaps are separate timeouts and size limits per traffic class, and no diagnostic state. If the TLS RNG fails to install, `client.c:87` logs it and carries on. Cobalt refuses. | **Adapt** (step 2) | `src/net/` (fetch), `src/api/` (XRPC) |
| 3 | One long-lived worker with a job queue (`session.c:563` `worker_main`, `:747` `submit`, `:808` `poll`). Job input is copied under the lock, and each job is timed in the log. | `app/app.c:153` `loader_start` creates a thread per load; `consume_loader` (`:233`) joins it. | Every load pays for thread creation and a 128 KiB stack allocation (`cpu_thread.c:15`). Only one load can be in flight. | **Adapt** (step 3). Consider Wolfram's `wf_xrpc_query_async` (`xrpc.h:~495`) before building a queue, so Lumen does not duplicate Wolfram. | `src/app/` (scheduling), `src/api/` (calls) |
| 4 | A short-lived, single-flight body cache, so the TV and GamePad image caches share one download (`net/http.c:321-370`). | `app.c:420-421` creates two image caches. Each has its own worker and fetches the same URL on its own. | Thumbnails are downloaded twice and decoded twice. | **Adopt**, with a byte ceiling (step 4) | `src/net/` |
| 5 | Failure → user-facing text from the job kind and `wf_status` (`session.c:279`), using `wolfram/failure.h`. | `app.c:218` `status_text` is a local switch. | `failure.h` exists at the Lumen pin. | **Adapt** (step 5) | `src/app/`, `src/ui/` |
| 6 | Persistent entropy seed with load, rotate, save and commit (`util/entropy*.c`, `rng.c`). | `util/rng.c` plus `main.c:98`, which refuses HTTPS without a seed. | Already equivalent. | **Keep Lumen** | — |
| 7 | `nn::ac` connectivity probe (`net/net.c`). | None. WUT owns `nn::ac` (`main.c:6`). | AGENTS.md forbids initialising it twice. | **N/A.** At most a query-only status call, if one exists without init. | — |
| 8 | Encrypted session store (`cache/session_store.c`). | None. | Lumen is a viewer and has no credentials. | **N/A** until sign-in exists | `src/storage/` |
| 9 | All workers go through one helper. | `playback/player.c:1307` calls `SDL_CreateThread` directly and bypasses `lumen_cpu_thread`. | Inconsistent core placement. | **Fix** as part of step 1 | `src/playback/` |

All the Wolfram calls these patterns rely on are present at the current pin
(`892272f` on `main`, clean per `setup-wolfram.sh --check-only`; also present at `9956ae3` on the pending bump branch):

- `set_https_only`
- `set_max_redirects`
- `set_total_timeout_ms`
- `set_tls_rng`
- `wf_http_get_limited`
- `failure.h`

No Wolfram bump is needed for this plan.

## Migration order

Each step is one PR. Each must build, keep `make test` green, and name its
verification environment.

1. **Thread placement.**
   - Log the main thread's `OSGetCoreId()` at info level at startup.
   - Run in the emulator, then on hardware.
   - Choose worker cores and priorities from the result.
   - Route `player.c` through `lumen_cpu_thread`.
   - Acceptance: a hardware run recorded in `docs/TESTING.md`. The emulator's
     scheduler differs from the console's.
2. **Split the clients.**
   - Add `src/net/fetch.{c,h}`: a credential-free client for thumbnails,
     segments and ranges, with its own timeout and size cap.
   - Add a state/reason enum.
   - Treat a failed TLS RNG install as fatal.
   - `api/client.c` keeps XRPC only.
3. **Long-lived worker.**
   - Replace the per-load thread with a persistent worker and a bounded
     queue, or with Wolfram async handles.
   - Keep the late-response guard in `app/request_match.c` and its host tests
     unchanged.
4. **Shared image bodies.**
   - Add a single-flight cache with a fixed slot count and byte ceiling.
   - Key it by URL, but never log the key; use `lumen_redact_url`.
   - Either merge the two image workers or have both read the shared bodies.
5. **Failure text.** Build it on `wolfram/failure.h`. Delete the local switch.

## Constraints carried into every step

- Do not paste Cobalt code. Cite `path:line` in commit messages when following
  a pattern.
- Do not reimplement in Lumen anything Wolfram already provides.
- Every cache and queue gets a fixed upper bound.
- No URLs, bodies or tokens in logs (`tests/check_log_redaction.py`).
- `src/net/tls_probe.*` and `src/util/alloc_probe.*` are untracked
  diagnostics. They are not part of this plan.
