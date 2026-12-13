# NginxWatch engineering audit

Audit date: 2026-12-13. Baseline: commit `0c62b05` (tip of `main`; the repository has no `development` branch).

## Scope and method

Every tracked file was read: `README.md`, `Makefile`, `nginxwatch.conf.example`, `include/`, all of `src/`, `tests/`, `deploy/`, `scripts/`, `examples/`, `docs/` and `.gitignore`. There were no GitHub Actions workflows.

The baseline was built and tested on Ubuntu 24.04 (g++ 13.3, libcurl 8.5, nginx 1.24, OpenSSL 3.0). It compiled without warnings and passed 46 unit checks and 12 integration tests. Suspected defects were then reproduced against the baseline binary with small fixtures before being recorded here. Static analysis used cppcheck, clang-tidy, shellcheck and `systemd-analyze security`.

## Architecture summary

| Area | Files | Behaviour |
| --- | --- | --- |
| Entry point | `src/main.cpp` | Parses `-c`, `--once`, `--test-email`; initialises libcurl; installs SIGINT/SIGTERM handlers; maps exceptions to exit code 2 |
| Settings | `src/config/` | `key = value` file, allow-listed keys, duplicate detection, range and TLS checks |
| Discovery | `src/nginx/` | Tokenises each regular file directly in `nginx_dir`, tracks block scopes, collects `server_name` and `listen` from `server` blocks outside `stream`/`mail` |
| Checks | `src/http/` | One libcurl easy handle per request. Local path pins the host to `local_address` with `CURLOPT_RESOLVE` and disables proxies; public path uses normal DNS and proxy environment. 100–499 healthy, redirects not followed, TLS verified |
| State | `src/monitor/updateState.cpp` | Per-endpoint failure counter; DOWN at the threshold, RECOVERED on the first healthy round |
| Alerts | `src/monitor/handleEvent.cpp`, `src/email/` | Logs the event, then sends one email through libcurl SMTP with mandatory TLS; failed sends are retried next round |
| Loop | `src/cli/runForever.cpp` | Rescans nginx each round, prunes removed endpoints, sleeps in 100 ms ticks so signals are noticed |
| Deployment | `deploy/nginxwatch.service` | Dedicated user, `ProtectSystem=strict`, `StateDirectory`, secrets via `EnvironmentFile` |

## Findings

Severity reflects impact on a monitor whose single job is to alert reliably. "Reproduced" means the defect was demonstrated against the baseline binary.

### CRITICAL

None found. No memory-safety defect, credential leak, command execution or TLS-verification bypass was identified.

### HIGH

| ID | Finding | Evidence |
| --- | --- | --- |
| H1 | One unreadable, malformed or broken-symlink file aborts discovery for the whole directory. In continuous mode the entire round is skipped, so **no site is checked**, the same error is logged every round and no email is sent. A typo in one site file silently disables monitoring of every other site. | Reproduced: adding an unterminated `server {` file while running stopped all checks and logged `ERROR … Incomplete nginx block` every second. |
| H2 | A log write failure (disk full, permission change, log path replaced) throws out of the monitoring loop. The process exits with status 2; systemd restarts it, the startup log line fails again, and monitoring and alerting stop completely, typically exactly when the server is in trouble. | Reproduced: replacing the log file with a directory made the running monitor exit 2 on the next event. |
| H3 | The tokenizer treats `#`, quotes and `}` as special in the middle of a word, unlike nginx, which only recognises them at the start of a token. An unquoted `#` mid-word (for example `return 301 https://example.com/#top;`) silently swallows the rest of the line, merging the next directive into it and dropping a following `server_name`. A mid-word quote or `}` raises a parse error on a configuration nginx accepts, which together with H1 stopped all monitoring. | Reproduced: `add_header X a#b;` followed by `server_name lost.example;` discovered nothing; `return 200 Hello"World;` and `rewrite ^/x}y /z;` raised errors. |

### MEDIUM

| ID | Finding |
| --- | --- |
| M1 | Graceful shutdown waits for the in-flight HTTP request (up to `timeout_sec`, which may be 86400) and SMTP submission (30 s). systemd's default 90 s stop timeout can then SIGKILL the service. Reproduced: SIGTERM took 19 s with `timeout_sec = 20`. |
| M2 | Email retry is unbounded within a round: every pending event retries every round with a 30 s timeout each, so during a network or SMTP outage a round with many DOWN sites stalls for minutes. A failed DOWN/RECOVERED event is re-logged in full on every retry, and the SMTP failure reason goes only to stderr, not to the log. |
| M3 | Alert messages have no `Date`, `Message-ID`, `MIME-Version` or `Content-Type` header. `Date` is mandatory under RFC 5322; missing headers hurt deliverability and spam scoring. |
| M4 | `listen … proxy_protocol` listeners are checked with plain HTTP, which nginx rejects, producing a permanent false DOWN. |
| M5 | Local checks always connect to `local_address` (default 127.0.0.1). Sites bound to a specific address (`listen 10.0.0.5:80`) or only to IPv6 (`listen [::]:80`, which is IPv6-only by default) fail locally and produce false DOWN alerts. |
| M6 | The legacy `ssl on;` directive, still accepted by nginx 1.24 (Ubuntu 24.04), is ignored, so those HTTPS listeners are checked as plain HTTP and always fail. |
| M7 | `http_ca_file` and `smtp_ca_file` are not validated. A missing or unreadable file makes every HTTPS check or every email fail at runtime, producing false DOWN alerts for every HTTPS site. |
| M8 | Every regular file in `nginx_dir` is parsed, but nginx's stock configuration includes only `conf.d/*.conf`, and its glob skips dotfiles. Disabled files (`site.conf.disabled`, editor swap files, `.bak`) are monitored and raise false alerts. |
| M9 | The systemd unit lacks capability, system-call, address-family and kernel protections (`systemd-analyze security`: 8.3 EXPOSED), has no stop timeout matched to the shutdown behaviour, and restarts without backoff. |
| M10 | No continuous integration: builds, warnings and tests are not checked on push. |

### LOW

| ID | Finding |
| --- | --- |
| L1 | Configuration errors for unknown keys and lines without `=` report only the line number, not the setting; duplicate errors have no line number; quoted values and a UTF-8 byte-order mark produce confusing downstream errors. |
| L2 | `mail_from`, `mail_to` and `smtp_user` are only checked for CR, LF and angle brackets. Spaces or a missing `@` are accepted and fail only when the first alert is sent. `smtp_url` with embedded credentials is accepted. |
| L3 | `health_path` may contain spaces, tabs or other control characters, producing an invalid URL so every check fails. |
| L4 | All-numeric server names such as `12345` or `1.2.3` are accepted; libcurl treats them as shorthand IPv4 addresses, so the wrong address is monitored. Backslash escapes are dropped (`exa\mple.com` becomes `example.com`) where nginx keeps unknown escapes. |
| L5 | Untrusted text reaches the log and email body without control-character filtering: curl errors can include the peer certificate subject, and parse errors include nginx token values. This allows log-line injection. |
| L6 | Discovery errors are logged every round (log growth), while added or removed endpoints are not logged at all. |
| L7 | libcurl handles and lists are released manually; an exception between creation and cleanup leaks them. `std::localtime` returning null is not handled. |
| L8 | `smtp_user` without any password, and a world-readable settings file containing `smtp_pass`, are not reported until an alert fails. |
| L9 | Usage text for argument errors goes to stdout. The RECOVERED duration is measured from the DOWN declaration rather than the first failure, understating outages. Timestamps carry no time zone. |
| L10 | A `server` block containing `include` may get its `listen` or `server_name` from the included file, which is not read; no warning is given, so the endpoint may be guessed wrongly as port 80. |
| L11 | Files are read whole with no size limit; a large file misplaced in `nginx_dir` is loaded into memory every round. |

### INFORMATIONAL

| ID | Note |
| --- | --- |
| I1 | A monitor on the same machine cannot report total power or network loss, and public checks from the same machine are not independent external monitoring (already documented). |
| I2 | Checks are sequential; round duration grows with site count and timeouts (documented). |
| I3 | The full response body of `health_path` is downloaded each check; a lightweight health endpoint is recommended for large pages. |
| I4 | State is in memory; restarts reset failure counts and outage history (documented). |
| I5 | SIGHUP uses the default action (terminate); under systemd the service is then restarted. |
| I6 | One recipient address is supported. |
| I7 | nginx `include` directives are not followed, and Lua or other module-specific block syntax is not supported (documented in part). |
| I8 | Under systemd every log line appears in both the journal and the log file. |

## Strengths observed

- TLS verification is never disabled; SMTP refuses plaintext; the local path preserves the Host header and SNI and bypasses proxies.
- No subprocesses, shell calls or temporary files in the application.
- Settings use an allow-list and duplicate detection; `health_path` rejects CR/LF.
- Integration tests use only local fixtures, including a real temporary nginx when installed.

## Resolution

All HIGH, MEDIUM and LOW findings were fixed on branch `fix/monitoring-production-hardening`. [VALIDATION.md](VALIDATION.md) lists, for each finding, how it was fixed and which test covers it, and what could not be verified in the audit environment (the sandboxed unit running under systemd, an IPv6-only listener, a real mail provider, and the first CI run on GitHub). The informational items remain design limits and are documented in [PRODUCTION_READINESS.md](PRODUCTION_READINESS.md).
