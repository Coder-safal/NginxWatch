#include "nginxwatch.hpp"

void runForever(const Config& cfg) {
  const std::string dir = cfgGet(cfg, "nginx_dir", "/etc/nginx/sites-enabled");
  const std::string suffix = cfgGet(cfg, "nginx_file_suffix");
  const std::string logPath = cfgGet(cfg, "log_file", "nginxwatch.log");
  const int interval = cfgInt(cfg, "interval_sec", 30);
  const int failsNeeded = cfgInt(cfg, "fails_before_down", 3);
  const bool useLocal = cfgInt(cfg, "check_local", 1) != 0;
  const bool usePublic = cfgInt(cfg, "check_public", 1) != 0;
  std::map<Site, State> states;
  std::map<Site, Event> pending;
  // Fail visibly at startup when nothing can be monitored.
  Discovery found = scanNginxDir(dir, suffix, ignoreList(cfg), {});
  if (found.sites.empty()) {
    std::string why = found.errors.empty() ? "" : " (" + found.errors.front() + ")";
    throw std::runtime_error("No testable sites found in " + dir + why);
  }
  logLine(logPath, "[" + nowString() + "] nginxwatch started, watching " + dir);
  if (!emailConfigured(cfg)) logLine(logPath, "Email is disabled; events will be logged only.");
  std::set<std::string> reported;  // discovery messages already logged, to avoid repeats
  bool first = true;
  while (!stopRequested) {
    try {
      if (!first) {
        try {
          found = scanNginxDir(dir, suffix, ignoreList(cfg), found.files);
        } catch (const std::exception& e) {
          // Keep checking the last known endpoints when the directory itself is unreadable.
          found.errors = {sanitizeText(e.what()) + " (still checking the last known sites)"};
          found.notes.clear();
        }
      }
      first = false;
      std::set<std::string> current;
      for (const auto& error : found.errors) current.insert("WARNING discovery: " + error);
      for (const auto& note : found.notes) current.insert("NOTE discovery: " + note);
      for (const auto& message : current)
        if (!reported.count(message)) logLine(logPath, "[" + nowString() + "] " + message);
      if (found.errors.empty() && std::any_of(reported.begin(), reported.end(), [](const std::string& m) {
            return m.compare(0, 8, "WARNING ") == 0; }))
        logLine(logPath, "[" + nowString() + "] discovery problems resolved");
      reported = current;
      const auto& sites = found.sites;
      for (auto it = states.begin(); it != states.end();) {
        if (!sites.count(it->first)) { pending.erase(it->first); it = states.erase(it); }
        else ++it;
      }
      for (const auto& site : sites) {
        if (stopRequested) break;
        const Result local = useLocal ? httpCheck(site, true, cfg) : Result{};
        const Result pub = usePublic ? httpCheck(site, false, cfg) : Result{};
        if (stopRequested) break;  // an interrupted check is not a failed check
        State& st = states[site];
        const Event ev = updateState(st, isHealthy(local, pub, useLocal, usePublic), failsNeeded);
        // A new transition supersedes an undelivered event, so stale alerts aren't sent.
        if (ev != Event::None) pending[site] = ev;
        auto it = pending.find(site);
        if (it != pending.end() && handleEvent(it->second, site, st, local, pub,
                                              cfg, useLocal, usePublic, logPath)) pending.erase(it);
      }
    } catch (const std::exception& e) {
      logLine(logPath, "[" + nowString() + "] ERROR " + sanitizeText(e.what()));
    }
    for (int tick = 0; tick < interval * 10 && !stopRequested; ++tick)
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  logLine(logPath, "[" + nowString() + "] nginxwatch stopped");
}
