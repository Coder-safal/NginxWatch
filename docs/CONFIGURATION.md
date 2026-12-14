# Configuration

Copy `nginxwatch.conf.example` to `nginxwatch.conf`, then edit it. Use `key = value`, one setting per line. Blank lines and lines beginning with `#` are ignored. Values are literal: do not add inline comments, shell variables or `~` expansions. A value wrapped in quotation marks is refused rather than used with the quotes. Unknown keys, duplicate keys, lines without `=` and invalid numbers cause an error that names the file, the line and the setting, for example `Unknown setting at /etc/nginxwatch/nginxwatch.conf:7: mail_too`. A UTF-8 byte order mark at the start of the file is ignored.

The settings file must exist. Paths are relative to the process working directory; absolute paths are easiest for deployment. Settings load at startup, so restart after editing them. nginx files are rescanned automatically.

| Setting | Default | Meaning |
| --- | --- | --- |
| `nginx_dir` | `/etc/nginx/sites-enabled` | Folder containing complete nginx site definitions |
| `nginx_file_suffix` | empty | Only read files ending in this suffix, e.g. `.conf` for `conf.d`; no `/` or spaces. Files starting with `.` are always skipped |
| `interval_sec` | `30` | Wait after a complete round; 1–86400 seconds |
| `fails_before_down` | `3` | Consecutive unhealthy rounds before DOWN; 1–86400 |
| `timeout_sec` | `10` | Maximum duration of each individual HTTP request; 1–86400 seconds |
| `check_local` | `1` | Check via `local_address`; 0 or 1 |
| `check_public` | `1` | Check via normal DNS; 0 or 1 |
| `local_address` | `127.0.0.1` | Address for local checks of listeners bound to all IPv4 addresses (`listen 80`); IPv4 or IPv6, without square brackets |
| `health_path` | `/` | Request path for all sites, e.g. `/health`; must start with `/`, no spaces, `#` or control characters |
| `http_ca_file` | system trust | Optional CA certificate bundle for HTTPS checks against private certificates; must be a readable file |
| `ignore` | empty | Comma-separated exact domains to skip, case insensitive |
| `log_file` | `nginxwatch.log` | Append-only event log, also printed to stdout |
| `smtp_url` | empty | SMTP endpoint; empty disables email unless `mail_to` is set |
| `smtp_user` | empty | SMTP authentication username; omit for a trusted relay without authentication |
| `smtp_pass` | empty | SMTP password; prefer environment variable `SMTP_PASS` |
| `mail_from` | `smtp_user` | Sender address, without a display name or angle brackets. Required when `smtp_user` is not an email address |
| `mail_to` | empty | One recipient address, without a display name or angle brackets |
| `smtp_starttls` | `0` | Must be 1 with a `smtp://` endpoint |
| `smtp_ca_file` | system trust | Optional CA certificate bundle for a private SMTP server; must be a readable file |

Local checks connect to the address in each `listen` directive: `listen 127.0.0.2:80` is checked at 127.0.0.2, `listen [::1]:443 ssl` at ::1, and `listen [::]:80` (IPv6 only) at ::1, or at `local_address` when that is an IPv6 address. Listeners on all IPv4 addresses, hostnames, or a site that also listens on all IPv4 addresses use `local_address`. The Host header and TLS name are always the site's own name.

At least one of `check_local` or `check_public` must be enabled. When both are enabled, both must succeed for the site to be healthy. Checks are sequential: a round can take up to approximately `site count × enabled paths × timeout_sec`, plus email time. `interval_sec` is a wait between rounds, not a fixed start-to-start schedule.

## Email example

Add the settings supplied by your mail provider:

```ini
smtp_url = smtps://smtp.example.com:465
smtp_user = monitor@example.com
mail_from = monitor@example.com
mail_to = you@example.com
```

Alternatively, use STARTTLS:

```ini
smtp_url = smtp://smtp.example.com:587
smtp_starttls = 1
```

Both modes require encrypted SMTP and validate the server certificate. Plaintext SMTP is rejected. Set your password in the shell before running:

```bash
read -rsp 'SMTP password: ' SMTP_PASS; echo
export SMTP_PASS
./build/nginxwatch --test-email
```

`SMTP_PASS` overrides `smtp_pass`, including when the environment variable is empty. Use a provider-issued app password when your provider requires one. Protect any configuration containing credentials with `chmod 600 nginxwatch.conf`; nginxwatch warns at startup when a file containing `smtp_pass` can be read by every user, and when `smtp_user` is set but no password is available. Never put credentials in `smtp_url` (`smtps://user:pass@host` is refused). The password is never written to output or logs.

Each message carries `Date`, `From`, `To`, `Subject`, `Message-ID`, `MIME-Version` and a UTF-8 plain-text `Content-Type`, which mail providers expect. A failed `--test-email` prints the reason, for example `Test email FAILED: Login denied`.

Successful SMTP submission means the SMTP server accepted the message, not that it reached the inbox. Check spam and provider delivery logs if necessary.

## Alert behavior

Continuous mode logs each DOWN or RECOVERED transition once and sends one notification per transition after successful SMTP submission. DOWN messages say how many rounds failed and when failures started; RECOVERED messages say roughly how long the site was down.

A failed submission is logged with its reason and attempt number, for example `ERROR email for DOWN https://example.com:443 failed (attempt 2): Couldn't connect to server; retrying next round`, and retried on the next round. After one failed submission, no further messages are attempted in that round, so an SMTP outage costs at most one connection attempt per round however many sites are down. A newer transition replaces an older undelivered notification. Undelivered notifications are counted in the log at shutdown. SMTP ambiguity can still cause duplicate deliveries; there is no exactly-once delivery guarantee.

State and pending notifications live in memory. Restarting resets failure counts and outage history. Sites added or removed in nginx are logged (`now checking:` / `no longer checking:`). When one nginx file cannot be read or parsed, a warning is logged once, the other files are still checked, and that file's endpoints from its last readable version keep being checked; a note is logged when the problem clears. If `nginx_dir` itself cannot be read, the last known sites keep being checked. Discovery problems are not emailed.

If the log file cannot be written (permissions, disk full, replaced by a directory), one warning goes to standard error, events keep going to standard output (the systemd journal) and alerts keep being sent.
