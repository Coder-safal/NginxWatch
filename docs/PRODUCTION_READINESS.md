# Production readiness

An honest assessment of what nginxwatch can be relied on for, what was verified, and what still needs checking on the server where it will run. Statuses: **VERIFIED** (tested here), **COMPLETED** (implemented, not exercised in a real deployment), **NOT VERIFIED**, **PENDING**.

## Summary

The code, tests and service definition are in a state suitable for a careful production rollout on one server. It is **not yet verified as production-ready**: the hardened systemd unit has not run under a real systemd, alerts have not been delivered through a real mail provider, and the CI workflow has not run on GitHub. Complete the checklist below on the target server before relying on alerts.

## Areas

| Area | Status | Notes |
| --- | --- | --- |
| Health checks (local and public) | VERIFIED | HTTP 100–499 healthy; 5xx, connection errors, TLS failures and timeouts fail; redirects not followed; Host header and SNI preserved; local checks bypass proxies and connect to the bound listen address |
| DOWN/RECOVERED logic | VERIFIED | DOWN after `fails_before_down` failed rounds (default 3), RECOVERED on the first healthy round, no duplicate events, no alert for intermittent single failures |
| nginx parsing | VERIFIED | nginx tokenizer rules, per-file isolation, `ssl on`, bound and IPv6 addresses, `proxy_protocol`, dotfiles, optional suffix; real nginx 1.24 end-to-end test. IPv6 loopback check NOT VERIFIED here |
| Email | VERIFIED with local fixtures | Implicit TLS and STARTTLS with certificate validation, SMTP AUTH, standard headers, failure reasons, one failed attempt per round, no password in output. Real provider NOT VERIFIED |
| Configuration validation | VERIFIED | Clear errors naming file, line and setting |
| systemd service | COMPLETED | Sandbox rated 1.2 (OK), restart backoff, prompt stop. Running under systemd NOT VERIFIED |
| Resource use and stability | VERIFIED | ASan/UBSan and Valgrind clean; 90 s soak with constant memory (12 MB) and descriptors (3) |
| Security | VERIFIED | TLS verification never disabled, plaintext SMTP refused, credentials not accepted in URLs or printed, control characters stripped from logs, no shell or subprocess use, systemd sandbox |
| Documentation | COMPLETED | README, configuration, deployment, troubleshooting, development, audit, validation |
| CI | COMPLETED | Workflow written and each step run locally; first GitHub run PENDING |

## Before relying on alerts (on the target server)

1. Build and run `make test` on the server, or use a CI-built binary from the same Ubuntu release.
2. Install as in [DEPLOYMENT.md](DEPLOYMENT.md), then `sudo systemctl status nginxwatch` and `journalctl -u nginxwatch -n 50`. Confirm the startup line lists the expected number of endpoints and there are no `Permission denied` or `Operation not permitted` messages from the sandbox.
3. Run `sudo -u nginxwatch /opt/nginxwatch/nginxwatch -c /etc/nginxwatch/nginxwatch.conf --once` and compare the endpoint list with your sites.
4. Send a test email with `--test-email` and confirm it arrives (check spam).
5. Cause a controlled outage of one non-critical site (for example `return 503;` on a test vhost), confirm a DOWN email after about `fails_before_down × (interval_sec + check time)`, restore it and confirm RECOVERED.
6. Stop and start the service and confirm `nginxwatch stopped` appears promptly in the journal.
7. Install the logrotate file.
8. Set up independent monitoring of this server from somewhere else (see limits).

## Known limits

- **Same-machine monitoring cannot detect a total outage.** If the server loses power, network or crashes, nginxwatch stops too and sends nothing. Pair it with an external uptime check, or run a second copy elsewhere with `check_local = 0`.
- **Public checks from the same server are not independent.** They use the server's own DNS resolver, routes and firewall, and may hairpin through the same network; a public check can pass while outside visitors fail.
- **HTTP availability, not content.** Any status 100–499 counts as up, including 404 and redirects. Use a dedicated `health_path` that returns 5xx when the application is unhealthy.
- **Only documented nginx constructs are understood.** `include` is not followed, variables and templating are not evaluated, regex and wildcard names are skipped, `proxy_protocol`, Unix-socket and QUIC-only listeners are skipped. See [TROUBLESHOOTING.md](TROUBLESHOOTING.md#supported-nginx-configuration).
- **State is in memory.** A restart resets failure counts; a site that is down at startup produces a DOWN alert again after the threshold.
- **Checks are sequential.** A round takes up to `endpoints × enabled paths × timeout_sec`; many slow endpoints delay alerts.
- **Email delivery is at-least-once at best.** SMTP acceptance is not inbox delivery, and an SMTP failure after the server accepted a message can cause a duplicate. Alerts not delivered by shutdown are discarded (the count is logged).
- **One recipient.** Use a mailing list or alias for several people.
