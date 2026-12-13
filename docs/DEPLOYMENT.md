# Run continuously with systemd

Build and test from the project folder first:

```bash
make -j2
make test
```

The supplied service uses a dedicated `nginxwatch` user and stores its log in `/var/lib/nginxwatch`. These commands require a Linux system with systemd and administrator access.

## 1. Install the executable and settings

```bash
id nginxwatch >/dev/null 2>&1 || sudo useradd --system --no-create-home --shell /usr/sbin/nologin nginxwatch
sudo install -d -m 755 /opt/nginxwatch
sudo install -d -m 750 -o root -g nginxwatch /etc/nginxwatch
sudo install -m 755 build/nginxwatch /opt/nginxwatch/nginxwatch
sudo install -m 640 -o root -g nginxwatch nginxwatch.conf.example /etc/nginxwatch/nginxwatch.conf
sudoedit /etc/nginxwatch/nginxwatch.conf
```

Set `nginx_dir` and email settings. Keep `log_file = nginxwatch.log` to write into the service working directory. Verify that the service user can read the enabled-site files and their symlink targets. Grant access to the needed files or deploy a readable copy of just the site definitions; avoid making private TLS keys readable.

## 2. Set the SMTP password (if using email)

```bash
sudo install -m 600 /dev/null /etc/nginxwatch/secret.env
sudoedit /etc/nginxwatch/secret.env
```

Add a single line (systemd environment-file syntax, no `export`):

```ini
SMTP_PASS=your-provider-password
```

systemd reads this root-owned file before starting the service as `nginxwatch`. The environment file is optional when email is disabled. Never commit real credentials.

## 3. Install and start the service

From the project folder:

```bash
sudo install -m 644 deploy/nginxwatch.service /etc/systemd/system/nginxwatch.service
sudo systemctl daemon-reload
sudo systemctl enable --now nginxwatch
sudo systemctl status nginxwatch
sudo journalctl -u nginxwatch -n 50 --no-pager
```

The service creates `/var/lib/nginxwatch` through `StateDirectory`. On SIGTERM it abandons any HTTP or SMTP request in progress, logs `nginxwatch stopped` and exits within about a second (`TimeoutStopSec=30` is a safety margin). After a failure it restarts after 5 seconds, with the delay growing to at most 5 minutes while failures continue, so an invalid configuration does not cause a tight restart loop. Fix the configuration and run `sudo systemctl restart nginxwatch`; if systemd reports the start limit was hit, run `sudo systemctl reset-failed nginxwatch` first.

### Sandboxing

The unit runs as the unprivileged `nginxwatch` user with no capabilities and a restricted sandbox: read-only system (`ProtectSystem=strict`), no home directories, private `/tmp` and devices, hidden other processes, kernel and cgroup settings protected, only IPv4, IPv6 and Unix sockets, no namespaces, realtime scheduling, SUID files or writable executable memory, and a system call allow-list of `@system-service` without privileged or resource-changing calls. `systemd-analyze security nginxwatch` rates it about 1.2 (OK); the original unit rated 8.3 (EXPOSED).

The only writable location is `/var/lib/nginxwatch`. If you set `log_file` to another absolute path, add that directory with `ReadWritePaths=` in a drop-in (`sudo systemctl edit nginxwatch`). If `nginx_dir` is under `/home`, set `ProtectHome=read-only` in a drop-in. If a sandbox setting conflicts with your system, check `journalctl -u nginxwatch` for `Permission denied` or `Operation not permitted` and relax only that setting in a drop-in rather than editing the shipped unit.

Check logs and verify a controlled outage and recovery before leaving it unattended. For a one-time SMTP test, run the executable with `--test-email` and the configured `SMTP_PASS` from a private shell; the service always runs in continuous mode.

## Update or remove

After building a new version:

```bash
sudo systemctl stop nginxwatch
sudo install -m 755 build/nginxwatch /opt/nginxwatch/nginxwatch
sudo systemctl start nginxwatch
```

After changing settings, run `sudo systemctl restart nginxwatch`. To stop automatic monitoring, run `sudo systemctl disable --now nginxwatch`.

## Log rotation

Events also go to the systemd journal. The log file is append-only; nginxwatch reopens it for every entry, so it can be rotated without restarting:

```bash
sudo install -m 644 deploy/nginxwatch.logrotate /etc/logrotate.d/nginxwatch
sudo logrotate --debug /etc/logrotate.d/nginxwatch
```

## Monitor from another machine

Copy complete nginx site definitions into a readable folder on that machine. Set `nginx_dir` to that folder, `check_local = 0`, and `check_public = 1`. Sync copies whenever nginx configuration changes. This mode does not discover remote nginx configuration automatically.
