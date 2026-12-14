#include "nginxwatch.hpp"

#include <functional>

int main() {
  int checks = 0;
  auto expect = [&](bool ok, const std::string& label) {
    ++checks;
    if (!ok) throw std::runtime_error("FAILED: " + label);
  };
  auto rejects = [&](const std::function<void()>& action, const std::string& label) {
    bool threw = false;
    try { action(); } catch (const std::exception&) { threw = true; }
    expect(threw, label);
  };
  try {
    expect(trim(" \t hello\r\n") == "hello", "trim whitespace");
    expect(split("a, , b", ',') == std::vector<std::string>({"a", "b"}), "split ignore list");
    expect(allDigits("123") && !allDigits("") && !allDigits("-1"), "decimal validation");
    expect(toCrlf("one\r\ntwo\n") == "one\r\ntwo\r\n", "CRLF normalization");
    const auto sites = parseSites(R"NGINX(
      # server { listen 9999; server_name fake.example; }
      http {
        upstream app { server 127.0.0.1:3000; }
        server {
          listen 80;
          listen [::]:80;
          listen 443 ssl;
          listen 8443 ssl;
          server_name Example.COM "www.example.com" _ *.example.com ~^regex$ $hostname "";
          location / {
            set $text "server { listen 9999; server_name fake.example; } # still a string";
            proxy_pass http://${backend};
          }
        }
        server { listen 80; server_name example.com; }
      }
      stream { server { listen 3306; server_name db.example.com; } }
    )NGINX");
    expect(sites.size() == 6, "all listeners, aliases, lowercase and deduplication");
    std::set<Site> indexed(sites.begin(), sites.end());
    expect(indexed.count({"example.com", 80, false, ""}), "HTTP endpoint");
    expect(indexed.count({"www.example.com", 8443, true, ""}), "nonstandard HTTPS endpoint");
    expect(parseSites("server { server_name default.example; }").front().port == 80,
           "implicit port 80");
    expect(!parseSites("server { listen 443; server_name plain.example; }").front().https,
           "port 443 does not imply TLS");
    expect(parseSites("server { listen unix:/tmp/nginx.sock; server_name unix.example; }").empty(),
           "Unix sockets skipped");
    expect(parseSites("server { listen 443 quic; server_name quic.example; }").empty(),
           "QUIC-only listener skipped");
    expect(parseListen({"127.0.0.1"}).port == 80, "address-only listener");
    expect(parseListen({"[::1]:8080"}).port == 8080, "IPv6 listener");
    expect(parseListen({"0.0.0.0:8443", "ssl"}).port == 8443 && parseListen({"0.0.0.0:8443", "ssl"}).ssl,
           "TLS option");
    expect(parseSites("server { listen 80; server_name 'quoted.example'; set $x 'a\\'b#{}'; }").size() == 1,
           "escaped quote and hash in strings");
    rejects([&] { parseSites("server { server_name a.example;"); }, "unclosed block");
    rejects([&] { parseSites("server { server_name a.example }"); }, "missing semicolon");
    rejects([&] { parseSites("server { server_name \"a.example; }"); }, "unclosed quote");
    rejects([&] { parseListen({"99999999999999999999"}); }, "port overflow");
    rejects([&] { parseListen({"65536"}); }, "port range");

    // --- nginx tokenizer: follows nginx's rules for where '#', quotes and '}' are special
    expect(tokenizeNginx("a#b c;") == std::vector<std::string>({"v:a#b", "v:c", ";"}),
           "hash inside a word is not a comment");
    expect(tokenizeNginx("a #comment ; {\nb;") == std::vector<std::string>({"v:a", "v:b", ";"}),
           "hash at token start is a comment to end of line");
    expect(tokenizeNginx("x Hello\"World;") == std::vector<std::string>({"v:x", "v:Hello\"World", ";"}),
           "quote inside a word is literal");
    expect(tokenizeNginx("rewrite ^/x}y /z;") ==
               std::vector<std::string>({"v:rewrite", "v:^/x}y", "v:/z", ";"}),
           "closing brace inside a word is literal");
    expect(tokenizeNginx("proxy_pass http://${up}/;") ==
               std::vector<std::string>({"v:proxy_pass", "v:http://${up}/", ";"}),
           "${variable} syntax stays inside the word");
    expect(tokenizeNginx("a\\x \"t\\tq\\\"\" b\\;c;") ==
               std::vector<std::string>({"v:a\\x", "v:t\tq\"", "v:b\\;c", ";"}),
           "nginx escape rules: known escapes converted, others kept");
    expect(tokenizeNginx("server{listen 80;}") ==
               std::vector<std::string>({"v:server", "{", "v:listen", "v:80", ";", "}"}),
           "braces and semicolons without spaces");
    expect(tokenizeNginx("a 'multi\nline' b\n  c;") ==
               std::vector<std::string>({"v:a", "v:multi\nline", "v:b", "v:c", ";"}),
           "multiline directive and quoted newline");
    expect(tokenizeNginx("").empty() && tokenizeNginx("  \n# only a comment\n").empty(),
           "empty and comment-only text");
    rejects([&] { tokenizeNginx("a \"b\"c;"); }, "text glued to a closing quote");
    rejects([&] { tokenizeNginx("a b\\"); }, "dangling escape");

    // --- regression: a mid-word '#' used to swallow the next directive (audit H3)
    {
      const auto s = parseSites("server { listen 80; return 301 https://a.example/#top;\n"
                                "server_name kept.example; }");
      expect(s.size() == 1 && s.front().host == "kept.example", "server_name after mid-word hash");
      expect(parseSites("server { listen 80; return 200 Hello\"World;\nserver_name q.example; }").size() == 1,
             "mid-word quote accepted like nginx");
      expect(parseSites("server { listen 80; rewrite ^/x}y /z; server_name b.example; }").size() == 1,
             "mid-word brace accepted like nginx");
      expect(parseSites("server { listen 80; server_name exa\\mple.com; }").empty(),
             "unknown escape kept, so the odd name is not monitored as example.com");
    }

    // --- listeners
    {
      const Listen pp = parseListen({"8080", "proxy_protocol"});
      expect(pp.port == 0 && !pp.skipped.empty(), "proxy_protocol listener skipped with a reason");
      std::vector<std::string> notes;
      expect(parseSites("server { listen 8080 proxy_protocol; server_name pp.example; }", &notes).empty() &&
             notes.size() == 1 && notes[0].find("proxy_protocol") != std::string::npos,
             "proxy_protocol reported as a discovery note");
      expect(parseListen({"[::]:80"}).address == "::", "IPv6 wildcard is IPv6-only by default");
      expect(parseListen({"[::]:80", "ipv6only=off"}).address.empty(), "dual-stack wildcard");
      expect(parseListen({"*:8080"}).address.empty() && parseListen({"*:8080"}).port == 8080, "*:port");
      expect(parseListen({"0.0.0.0"}).port == 80 && parseListen({"0.0.0.0"}).address.empty(),
             "IPv4 wildcard address only");
      expect(parseListen({"10.0.0.5:81"}).address == "10.0.0.5", "specific IPv4 address kept");
      expect(parseListen({"[2001:db8::5]"}).address == "2001:db8::5" &&
             parseListen({"[2001:db8::5]"}).port == 80, "IPv6 address without port");
      expect(parseListen({"localhost:8080"}).address.empty() && parseListen({"localhost:8080"}).port == 8080,
             "host name listen falls back to local_address");
      expect(parseListen({"443", "ssl", "http2", "default_server", "reuseport"}).ssl, "extra listen options");
      rejects([&] { parseListen({"[::1"}); }, "unterminated IPv6 bracket");
      rejects([&] { parseListen({"[::1]x"}); }, "garbage after IPv6 bracket");
      rejects([&] { parseListen({"127.0.0.1:80x"}); }, "non-numeric port");
      rejects([&] { parseListen({"0"}); }, "port zero");
      rejects([&] { parseListen({""}); }, "empty listen address");
      rejects([&] { parseListen({}); }, "listen without arguments");
      rejects([&] { parseSites("server { listen; server_name a.example; }"); }, "listen directive without value");
    }

    // --- server blocks
    {
      const auto v6only = parseSites("server { listen [::]:80; server_name v6.example; }");
      expect(v6only.size() == 1 && v6only.front().address == "::", "IPv6-only server keeps :: address");
      const auto both = parseSites("server { listen 80; listen [::]:80; server_name d.example; }");
      expect(both.size() == 1 && both.front().address.empty(), "IPv4 wildcard wins when both exist");
      const auto bound = parseSites("server { listen 10.0.0.5:80; listen 127.0.0.1:80; server_name b.example; }");
      expect(bound.size() == 1 && bound.front().address == "127.0.0.1", "loopback preferred among bound addresses");
      const auto sslOn = parseSites("server { listen 443; ssl on; server_name legacy.example; }");
      expect(sslOn.size() == 1 && sslOn.front().https, "legacy 'ssl on' marks listeners as HTTPS");
      expect(!parseSites("server { listen 443; ssl off; server_name off.example; }").front().https, "ssl off");
      std::vector<std::string> notes;
      parseSites("server { include snippets/listen.conf; server_name inc.example; }", &notes);
      expect(notes.size() == 1 && notes[0].find("include") != std::string::npos, "include inside server noted");
      const auto multi = parseSites("server { listen 80; server_name a.example; server_name b.example; }\n"
                                    "server { listen 81; server_name a.example; }");
      expect(multi.size() == 3, "repeated server_name directives and multiple server blocks");
      expect(parseSites("server { listen 80; server_name _; }").empty(), "catch-all server skipped");
      expect(parseSites("server { listen 80; server_name .example.com *.example.com www.example.*; }").empty(),
             "wildcard names skipped");
      expect(parseSites("server { listen 80; server_name ~^(?<sub>.+)\\.example\\.com$; }").empty(),
             "regex names skipped");
      expect(parseSites("server { listen 80; server_name $host; }").empty(), "variable names skipped");
      expect(parseSites("").empty() && parseSites("# nothing here\n").empty(), "empty files");
      expect(parseSites("http { server { listen 80; server_name nested.example;\n"
                        "  location / { if ($x) { return 403; } } } }").size() == 1, "nested blocks");
      expect(parseSites("mail { server { listen 25; server_name mx.example; } }").empty(), "mail blocks skipped");
      rejects([&] { parseSites("}"); }, "stray closing brace");
      rejects([&] { parseSites("{ }"); }, "block without a name");
      rejects([&] { parseSites("server { listen 80; server_name a.example; } listen"); }, "trailing directive");
      rejects([&] { parseSites("server { listen 70000; server_name a.example; }"); }, "invalid port in server");
    }

    // --- endpoint merging and names
    {
      expect(preferAddress("10.0.0.5", "") == "" && preferAddress("::", "127.0.0.1") == "::" &&
             preferAddress("10.0.0.9", "10.0.0.5") == "10.0.0.5" && preferAddress("::1", "127.0.0.1") == "127.0.0.1",
             "deterministic local address preference");
      std::set<Site> merged;
      mergeSite(merged, {"m.example", 80, false, "10.0.0.5"});
      mergeSite(merged, {"m.example", 80, false, ""});
      mergeSite(merged, {"m.example", 80, true, "::"});
      expect(merged.size() == 2 && merged.begin()->address.empty(), "endpoints merged by host, port and scheme");
      expect(!isTestableName("12345") && !isTestableName("1.2.3") && !isTestableName("999.1.1.1") &&
             !isTestableName("01.2.3.4") && isTestableName("10.1.2.3"), "numeric names must be dotted IPv4");
      expect(isTestableName("xn--bcher-kva.example") && isTestableName("a.example.") &&
             !isTestableName("a-.example") && !isTestableName(std::string(64, 'a') + ".example"),
             "DNS label rules");
      expect(sanitizeText("ok\r\nFAKE\tx\x7f") == "ok??FAKE?x?", "control characters neutralised");
    }
    expect(!isTestableName("bad_name.example") && !isTestableName("-bad.example") &&
           !isTestableName("a..example") && isTestableName("127.0.0.1"), "literal name validation");
    expect(siteKey({"a.example", 443, true, ""}) != siteKey({"a.example", 443, false, ""}),
           "scheme in state identity");
    expect(buildUrl({"a.example", 8443, true, ""}) == "https://a.example:8443/", "URL custom port");
    expect(buildUrl({"a.example", 80, false, ""}) == "http://a.example/", "URL default port");
    expect(localConnectAddress({"a.example", 80, false, ""}, "127.0.0.1") == "127.0.0.1" &&
           localConnectAddress({"a.example", 80, false, "::"}, "127.0.0.1") == "::1" &&
           localConnectAddress({"a.example", 80, false, "::"}, "::1") == "::1" &&
           localConnectAddress({"a.example", 80, false, "10.0.0.5"}, "127.0.0.1") == "10.0.0.5",
           "local connection address follows the listen directive");
    {
      Result r{true, 200, 3, "", "10.0.0.5"};
      expect(describe(r) == "OK 200 (3ms) via 10.0.0.5", "describe shows the local address");
      r = Result{false, 0, 0, "Connection refused", ""};
      expect(describe(r) == "FAIL Connection refused", "describe failure");
    }
    State state;
    expect(updateState(state, false, 3) == Event::None && state.fails == 1, "first failure");
    expect(updateState(state, true, 3) == Event::None && state.fails == 0, "failure reset");
    updateState(state, false, 3);
    updateState(state, false, 3);
    expect(updateState(state, false, 3) == Event::WentDown && state.isDown, "DOWN threshold");
    expect(updateState(state, false, 3) == Event::None && state.fails == 3, "no duplicate DOWN");
    expect(updateState(state, true, 3) == Event::Recovered && !state.isDown, "recovery event");
    expect(updateState(state, true, 3) == Event::None, "no duplicate recovery");
    {
      State s2;
      updateState(s2, false, 2);
      const std::time_t started = s2.downSince;
      expect(started != 0, "outage start recorded at first failure");
      expect(updateState(s2, false, 2) == Event::WentDown && s2.downSince == started,
             "DOWN keeps the first failure time");
      expect(updateState(s2, true, 2) == Event::Recovered && s2.downSince == started,
             "RECOVERED keeps the outage start for the duration");
      updateState(s2, true, 2);
      expect(s2.downSince == 0, "healthy round clears the outage start");
      State one;
      expect(updateState(one, false, 1) == Event::WentDown, "threshold of one");
      State flap;
      for (int i = 0; i < 10; ++i) {
        expect(updateState(flap, false, 3) == Event::None, "intermittent failure below threshold");
        expect(updateState(flap, true, 3) == Event::None, "intermittent recovery without DOWN");
      }
    }

    // --- events, logging and delivery (stdout captured to keep test output readable)
    {
      const fs::path dir = fs::temp_directory_path() / ("nginxwatch-unit-" + std::to_string(getpid()));
      fs::create_directories(dir);
      const std::string logPath = (dir / "events.log").string();
      std::ostringstream captured;
      std::streambuf* original = std::cout.rdbuf(captured.rdbuf());
      State st;
      st.downSince = std::time(nullptr) - 600;
      const Site site{"a.example", 443, true, ""};
      const Result bad{false, 0, 0, "Connection refused", "127.0.0.1"};
      const PendingAlert down = recordEvent(Event::WentDown, site, st, bad, bad, true, false, 3, logPath);
      const PendingAlert up = recordEvent(Event::Recovered, site, st, bad, bad, true, false, 3, logPath);
      PendingAlert unsent = down;
      const bool delivered = deliverAlert(unsent, site, {}, logPath);
      const fs::path blocked = dir / "blocked";
      fs::create_directories(blocked);
      bool threw = false;
      try { logLine(blocked.string(), "cannot be written to a directory"); } catch (...) { threw = true; }
      std::set<Site> before{{"gone.example", 80, false, ""}, {"kept.example", 80, false, ""}};
      std::set<Site> after{{"kept.example", 80, false, ""}, {"new.example", 80, false, ""}};
      std::map<Site, State> states;
      states[{"gone.example", 80, false, ""}].isDown = true;
      logDiscoveryChanges(before, after, states, logPath);
      std::cout.rdbuf(original);
      const std::string log = readFile(logPath);
      expect(down.subject == "DOWN: https://a.example:443" && up.subject == "RECOVERED: https://a.example:443",
             "alert subjects");
      expect(down.body.find("Local: FAIL Connection refused via 127.0.0.1") != std::string::npos &&
             down.body.find("Failed rounds: 3 in a row") != std::string::npos &&
             down.body.find("Public:") == std::string::npos, "DOWN body");
      expect(up.body.find("Was down for about 10 minute(s).") != std::string::npos, "RECOVERED duration");
      expect(log.find("] DOWN https://a.example:443\n") != std::string::npos &&
             log.find("] RECOVERED https://a.example:443\n") != std::string::npos, "events logged");
      expect(!delivered && unsent.attempts == 1 &&
             log.find("ERROR email for DOWN https://a.example:443 failed (attempt 1): email not configured") !=
                 std::string::npos, "failed delivery logged with its reason");
      expect(!threw && captured.str().find("cannot be written to a directory") != std::string::npos,
             "log file failure does not throw and still reaches stdout");
      expect(log.find("now checking:\n  http://new.example:80") != std::string::npos &&
             log.find("no longer checking:\n  http://gone.example:80 (was DOWN)") != std::string::npos,
             "discovery changes logged");
      expect(timeString(0).size() >= 25 && nowString().find(' ') == 10, "timestamps include the zone");
      fs::remove_all(dir);
    }
    {
      const fs::path dir = fs::temp_directory_path() / ("nginxwatch-scan-" + std::to_string(getpid()));
      fs::remove_all(dir);
      fs::create_directories(dir);
      auto put = [&](const std::string& name, const std::string& text) {
        std::ofstream(dir / name, std::ios::trunc) << text;
      };
      put("a.conf", "server { listen 80; server_name a.example; }");
      put("b.conf", "server { listen 80; server_name b.example; }");
      put(".hidden.conf", "server { listen 80; server_name hidden.example; }");
      put("c.conf.bak", "server { listen 80; server_name backup.example; }");
      fs::create_symlink(dir / "missing-target", dir / "dangling.conf");
      Discovery first = scanNginxDir(dir.string(), "", {"ignored.example"}, {});
      expect(first.sites.size() == 3 && first.errors.size() == 1 &&
             first.errors[0].find("dangling.conf") != std::string::npos, "broken symlink isolated, dotfile skipped");
      expect(scanNginxDir(dir.string(), ".conf", {}, {}).sites.size() == 2, "suffix filter");
      put("b.conf", "server { listen 80; server_name b.example;");
      const Discovery second = scanNginxDir(dir.string(), ".conf", {}, first.files);
      expect(second.sites.size() == 2 && second.sites.count({"b.example", 80, false, ""}) &&
             second.errors.size() == 2 &&
             std::any_of(second.errors.begin(), second.errors.end(), [](const std::string& e) {
               return e.find("b.conf") != std::string::npos &&
                      e.find("still checking 1 endpoint") != std::string::npos;
             }), "scan keeps previous endpoints of a broken file");
      put("huge.conf", std::string(4 * 1024 * 1024 + 1, '#'));
      const Discovery third = scanNginxDir(dir.string(), ".conf", {}, {});
      expect(std::any_of(third.errors.begin(), third.errors.end(), [](const std::string& e) {
               return e.find("huge.conf") != std::string::npos && e.find("4 MiB") != std::string::npos;
             }), "files over 4 MiB are not read");
      rejects([&] { scanNginxDir((dir / "nope").string(), "", {}, {}); }, "unlistable nginx_dir throws");
      fs::remove_all(dir);
    }
    const Result ok{true, 200, 1, "", ""};
    const Result fail{false, 502, 1, "HTTP 502", ""};
    expect(isHealthy(ok, fail, true, false), "local-only health");
    expect(isHealthy(fail, ok, false, true), "public-only health");
    expect(!isHealthy(ok, fail, true, true), "both paths required");
    validateConfig({});
    rejects([&] { validateConfig({{"timeout_sec", "0"}}); }, "zero timeout");
    rejects([&] { validateConfig({{"interval_sec", "-1"}}); }, "negative interval");
    rejects([&] { validateConfig({{"fails_before_down", "9999999999999999999"}}); }, "setting overflow");
    rejects([&] { validateConfig({{"check_public", "2"}}); }, "invalid boolean");
    rejects([&] { validateConfig({{"check_local", "0"}, {"check_public", "0"}}); }, "no checks");
    rejects([&] { validateConfig({{"health_path", "health"}}); }, "relative health path");
    rejects([&] { validateConfig({{"local_address", "127.0.0.1,evil"}}); }, "invalid local address");
    rejects([&] { validateConfig({{"smtp_url", "smtp://localhost:25"}, {"mail_to", "a@b"},
                                 {"mail_from", "c@d"}}); }, "plaintext SMTP refused");
    {
      const Config mail{{"smtp_url", "smtps://smtp.example.com:465"}, {"mail_to", "you@example.com"},
                        {"mail_from", "monitor@example.com"}};
      validateConfig(mail);
      auto with = [&](const std::string& key, const std::string& value) {
        Config c = mail;
        c[key] = value;
        return c;
      };
      rejects([&] { validateConfig(with("smtp_url", "smtps://user:secret@smtp.example.com")); },
              "credentials in smtp_url refused");
      rejects([&] { validateConfig(with("smtp_url", "smtps://")); }, "smtp_url without server");
      rejects([&] { validateConfig(with("mail_to", "a@b.example, c@d.example")); }, "several recipients refused");
      rejects([&] { validateConfig(with("mail_to", "Name <you@example.com>")); }, "display name refused");
      rejects([&] { validateConfig(with("mail_from", "monitor")); }, "sender without domain");
      {
        Config c = mail;
        c.erase("mail_from");
        c["smtp_user"] = "apikey";
        rejects([&] { validateConfig(c); }, "non-address smtp_user needs mail_from");
        c["smtp_user"] = "monitor@example.com";
        validateConfig(c);
      }
      rejects([&] { validateConfig(with("smtp_ca_file", "/nonexistent/ca.pem")); }, "missing smtp CA file");
      rejects([&] { validateConfig({{"http_ca_file", "/"}}); }, "directory as CA file");
      rejects([&] { validateConfig({{"health_path", "/a b"}}); }, "space in health_path");
      rejects([&] { validateConfig({{"health_path", "/a#b"}}); }, "fragment in health_path");
      rejects([&] { validateConfig({{"health_path", std::string("/a\tb")}}); }, "control in health_path");
      rejects([&] { validateConfig({{"nginx_file_suffix", "a/b"}}); }, "slash in suffix");
      validateConfig({{"nginx_file_suffix", ".conf"}, {"health_path", "/healthz?full=1"}});
      expect(isEmailAddress("a.b+c@sub.example.org") && !isEmailAddress("a@b") &&
             !isEmailAddress("a@@b.example") && !isEmailAddress("a@b..example") &&
             !isEmailAddress("a@b.example\r\n"), "email address syntax");
    }
    {
      const fs::path dir = fs::temp_directory_path() / ("nginxwatch-cfg-" + std::to_string(getpid()));
      fs::create_directories(dir);
      auto load = [&](const std::string& text) {
        const fs::path file = dir / "test.conf";
        std::ofstream(file, std::ios::trunc) << text;
        fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
        return loadConfig(file.string());
      };
      auto message = [&](const std::string& text) {
        try { load(text); } catch (const std::exception& e) { return std::string(e.what()); }
        return std::string();
      };
      expect(load("\xEF\xBB\xBFinterval_sec = 5\n# note\n\nhealth_path=/x = y\n") ==
                 Config({{"interval_sec", "5"}, {"health_path", "/x = y"}}), "BOM, comments and '=' in values");
      expect(message("a = 1\n").find("Unknown setting at") != std::string::npos &&
             message("a = 1\n").find(":1: a") != std::string::npos, "unknown key named with its line");
      expect(message("\ninterval_sec\n").find(":2: expected key = value") != std::string::npos,
             "missing '=' explained");
      expect(message("interval_sec = 1\ninterval_sec = 2\n").find("first set on line 1") != std::string::npos,
             "duplicate names both lines");
      expect(message("mail_to = \"you@example.com\"\n").find("without quotes") != std::string::npos,
             "quoted values refused");
      fs::remove_all(dir);
    }
    expect(ignoreList({{"ignore", "EXAMPLE.com, test.example"}}).count("example.com"),
           "case-insensitive ignore list");
    const auto mail = buildMailText("a@b", "c@d", "test", "hello\nworld",
                                    "Sun, 13 Dec 2026 15:00:00 +0000", "<1@b>");
    expect(mail.rfind("Date: Sun, 13 Dec 2026 15:00:00 +0000\r\n", 0) == 0 &&
           mail.find("\r\nFrom: <a@b>\r\nTo: <c@d>\r\nSubject: test\r\nMessage-ID: <1@b>\r\n") !=
               std::string::npos &&
           mail.find("MIME-Version: 1.0\r\nContent-Type: text/plain; charset=UTF-8\r\n") != std::string::npos &&
           mail.find("\r\n\r\nhello\r\nworld\r\n") != std::string::npos, "SMTP headers and CRLF body");
    {
      const std::string date = rfc5322Date(0);
      expect(date.size() == 31 && (date[26] == '+' || date[26] == '-') &&
             (date.find("Thu, 01 Jan 1970") == 0 || date.find("Wed, 31 Dec 1969") == 0 ||
              date.find("Fri, 02 Jan 1970") == 0), "RFC 5322 date format");
      const std::string a = makeMessageId("monitor@example.com"), b = makeMessageId("monitor@example.com");
      expect(a != b && a.front() == '<' && a.back() == '>' &&
             a.find("@example.com>") != std::string::npos, "unique Message-ID with sender domain");
      expect(makeMessageId("no-at-sign").find("@nginxwatch.invalid>") != std::string::npos,
             "Message-ID fallback domain");
      std::string why;
      expect(!sendEmail({}, "s", "b", &why) && why.find("not configured") != std::string::npos,
             "unconfigured email reports why");
      expect(!sendEmail({{"smtp_url", "smtps://localhost:1"}, {"mail_to", "a@b.example"},
                         {"mail_from", "c@d.example"}}, "bad\r\nBcc: x", "b", &why) &&
             why.find("newline") != std::string::npos, "header injection refused");
    }
    MailBody body{mail, 0};
    std::string uploaded;
    char chunk[7];
    size_t n;
    while ((n = readMailChunk(chunk, 1, sizeof(chunk), &body))) uploaded.append(chunk, n);
    expect(uploaded == mail, "SMTP body callback partial reads");
    setenv("SMTP_PASS", "from-environment", 1);
    expect(smtpPassword({{"smtp_pass", "from-file"}}) == "from-environment", "password precedence");
    unsetenv("SMTP_PASS");
    expect(smtpPassword({{"smtp_pass", "from-file"}}) == "from-file", "file password fallback");
    std::cout << checks << " unit checks passed\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
