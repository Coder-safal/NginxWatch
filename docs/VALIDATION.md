# Validation

What was checked after the fixes for the findings in [AUDIT_REPORT.md](AUDIT_REPORT.md), how, and what could not be checked. Statuses: **VERIFIED** (executed here and passed), **NOT VERIFIED** (could not be executed in this environment).

## Environment

Ubuntu 24.04.5 LTS container, g++ 13.3.0, libcurl 8.5.0 (OpenSSL), nginx 1.24.0, Python 3.13, cppcheck 2.13.0, clang-tidy 18.1.3, shellcheck 0.9.0, Valgrind 3.22.0, systemd 255 tools (systemd was not running as init). No IPv6 loopback address was available.

## Results

| Check | Command | Result | Status |
| --- | --- | --- | --- |
| Clean build | `make clean && make -j2` | No warnings | VERIFIED |
| Build with warnings as errors | `make -j2 CXXFLAGS='-O2 -std=c++17 -Wall -Wextra -Wpedantic -Werror'` | Builds | VERIFIED |
| Unit tests | `./build/unit_tests` | 165 checks passed, 0 failed (46 before the changes) | VERIFIED |
| Integration tests | `python3 tests/integration.py ./build/nginxwatch` | 22 tests: 21 passed, 0 failed, 1 skipped (IPv6 loopback unavailable); repeated 3 times without failure (12 before the changes) | VERIFIED |
| Real nginx end-to-end | part of the integration tests | Temporary nginx 1.24 on HTTP and HTTPS listeners | VERIFIED |
| AddressSanitizer and UBSan | `make sanitize` | All unit and integration tests pass, no sanitizer reports | VERIFIED |
| Valgrind | `make valgrind` | 0 errors, no definite or indirect leaks, unit tests and a `--once` run | VERIFIED |
| Resource stability | 90 s continuous run, 21 sites (one down), SMTP unreachable, 1 s interval | RSS flat at 12.2 MB, 3 file descriptors, 1 thread throughout; 89 failed SMTP attempts in about 90 rounds (one per round); DOWN logged once | VERIFIED |
| Shutdown latency | SIGTERM during a 30 s request with `timeout_sec = 20` | Exit 0 after 4 ms (19 s before the fix) | VERIFIED |
| cppcheck | `make lint` | No findings | VERIFIED |
| shellcheck | `make lint` | No findings | VERIFIED |
| clang-tidy | `bugprone-*`, `cert-*`, `performance-*`, `clang-analyzer-*` | Two `performance-inefficient-string-concatenation` notes remain on configuration error messages (run once, on failure only); accepted | VERIFIED |
| systemd unit syntax | `systemd-analyze verify deploy/nginxwatch.service` | Only the expected note that `/opt/nginxwatch/nginxwatch` is not installed here | VERIFIED |
| systemd exposure | `systemd-analyze security --offline=true deploy/nginxwatch.service` | 1.2 OK (8.3 EXPOSED before) | VERIFIED |
| System call filter coverage | every system call made during the full integration suite (traced with `strace -f`) compared with the unit's `SystemCallFilter` | All 38 calls allowed, none in the excluded `@privileged`/`@resources` groups | VERIFIED |
| Service running under systemd with the sandbox | install and start the unit | systemd was not the init system in this environment | NOT VERIFIED |
| IPv6-only listener local check | `test_local_check_uses_ipv6_listen_address` | Skipped: no `::1` here. Covered by unit tests of the address mapping | NOT VERIFIED |
| CI workflow on GitHub | `.github/workflows/ci.yml` | Each step was run locally; the workflow has not run on GitHub yet | NOT VERIFIED |
| Real SMTP provider, production nginx, DNS and firewall | — | Tests use local fixtures only | NOT VERIFIED |
| Secrets in the repository | `git grep` for private keys and `smtp_pass` values; review of the diff | None found | VERIFIED |

## Findings and their tests

| ID | Resolution | Covered by |
| --- | --- | --- |
| H1 | `scanNginxDir` reads each file separately. A file that cannot be read or parsed is reported, the others are checked, and its endpoints from the last readable version keep being checked. Problems are logged once, with a note when they clear. `--once` still checks the readable files and exits 2 to say results are incomplete. | integration `test_one_bad_file_does_not_stop_other_sites`, `test_discovery_errors_and_symlinks`; unit "scan keeps previous endpoints of a broken file" and broken-symlink checks |
| H2 | `logLine` never throws. A failing log file produces one warning on stderr; events still go to stdout and alerts are still sent. | integration `test_unwritable_log_file_keeps_monitoring_and_alerting`; unit "log file failure does not throw" |
| H3 | `tokenizeNginx` follows nginx: `#`, quotes, `;`, `{`, `}` are special only at the start of a token; nginx escape rules; unbalanced quotes reported. | unit tokenizer and regression checks; integration `test_dotfiles_suffix_and_nginx_syntax` |
| M1 | libcurl progress callback aborts HTTP and SMTP transfers on SIGINT/SIGTERM; `sigaction` handlers. | integration `test_signals_stop_promptly_during_slow_checks` (both signals, under 3 s) |
| M2 | One failed SMTP submission stops further attempts that round; each transition is logged once; failure reason and attempt number go to the log. | integration `test_email_headers_failure_reasons_and_storm_control`; unit delivery checks |
| M3 | Messages carry `Date`, `Message-ID`, `MIME-Version`, `Content-Type` and `Content-Transfer-Encoding`. | unit header, date and Message-ID checks; integration header assertions |
| M4 | `proxy_protocol` listeners are skipped with a note. | unit `parseListen`/`parseSites` checks; integration syntax test |
| M5 | Local checks connect to the address the listener is bound to (`listen 10.0.0.5:80`, `[::1]`, IPv6-only `[::]` to `::1`). | unit `localConnectAddress` and merge checks; integration `test_local_check_uses_bound_address` (IPv6 case NOT VERIFIED here) |
| M6 | `ssl on;` marks the server's listeners as HTTPS. | unit check; integration `test_legacy_ssl_on_is_https` |
| M7 | `http_ca_file` and `smtp_ca_file` must be readable files at startup. | unit validation checks; integration configuration error test |
| M8 | Dotfiles are skipped; optional `nginx_file_suffix`. | unit suffix and dotfile checks; integration `test_dotfiles_suffix_and_nginx_syntax` |
| M9 | Sandboxed unit, restart backoff, `TimeoutStopSec=30`. | `systemd-analyze verify` and `security`; system call trace above. Runtime under systemd NOT VERIFIED |
| M10 | GitHub Actions workflow. | Steps executed locally; first GitHub run NOT VERIFIED |
| L1 | Errors name file, line and setting; duplicates name both lines; BOM stripped; quoted values refused. | unit `loadConfig` checks; integration configuration error test |
| L2 | Address syntax checks for `mail_to` and the effective sender; `smtp_url` must name a server and carry no credentials. | unit validation checks; integration test checks that the secret in the URL is not echoed |
| L3 | `health_path` refuses spaces, `#` and control characters. | unit and integration validation checks |
| L4 | All-numeric names must be valid dotted IPv4; unknown escapes keep their backslash. | unit name and escape checks |
| L5 | `sanitizeText` replaces control characters in curl errors, discovery messages and configuration errors. | unit `sanitizeText` and `describe` checks |
| L6 | Discovery problems logged once; added and removed endpoints logged. | unit `logDiscoveryChanges`; integration discovery tests |
| L7 | `CurlEasy`/`CurlList` RAII wrappers; `localtime_r` failures handled. | Valgrind and ASan runs |
| L8 | Startup warnings for `smtp_user` without a password and for a world-readable file containing `smtp_pass`. | integration `test_smtp_authentication_never_logs_password` checks the password never appears in output |
| L9 | Usage to stderr on argument errors; outage duration measured from the first failure; timestamps include the UTC offset. | unit state and event checks; integration CLI test |
| L10 | `include` inside a server block produces a note. | unit `parseSites` note check |
| L11 | Files over 4 MiB are reported and not read. | unit "files over 4 MiB are not read" |

Informational items I1–I8 are documented in [PRODUCTION_READINESS.md](PRODUCTION_READINESS.md) and the guides; they are design limits, not defects.

## Reproducing

```bash
make clean && make -j2 && make test
make sanitize
make valgrind
make lint
systemd-analyze security --offline=true deploy/nginxwatch.service
```
