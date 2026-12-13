#include "nginxwatch.hpp"

namespace {

// Logs discovery warnings and notes only when they change, so a lasting problem does not
// fill the log with one line per round.
void logDiscoveryMessages(const Discovery& found, std::set<std::string>& reported,
                          const std::string& logPath) {
  std::set<std::string> current;
  for (const auto& error : found.errors) current.insert("WARNING discovery: " + error);
  for (const auto& note : found.notes) current.insert("NOTE discovery: " + note);
  for (const auto& message : current)
    if (!reported.count(message)) logLine(logPath, "[" + nowString() + "] " + message);
  const auto isWarning = [](const std::string& m) { return m.compare(0, 8, "WARNING ") == 0; };
  if (found.errors.empty() && std::any_of(reported.begin(), reported.end(), isWarning))
    logLine(logPath, "[" + nowString() + "] discovery problems resolved");
  reported = std::move(current);
}

}  // namespace

void runForever(const Config& cfg) {
  const std::string dir = cfgGet(cfg, "nginx_dir", "/etc/nginx/sites-enabled");
  const std::string suffix = cfgGet(cfg, "nginx_file_suffix");
  const std::string logPath = cfgGet(cfg, "log_file", "nginxwatch.log");
  const int interval = cfgInt(cfg, "interval_sec", 30);
  const int failsNeeded = cfgInt(cfg, "fails_before_down", 3);
  const bool useLocal = cfgInt(cfg, "check_local", 1) != 0;
  const bool usePublic = cfgInt(cfg, "check_public", 1) != 0;
  const bool emailOn = emailConfigured(cfg);
  std::map<Site, State> states;
  std::map<Site, PendingAlert> pending;

  // Fail visibly at startup when nothing at all can be monitored.
  Discovery found = scanNginxDir(dir, suffix, ignoreList(cfg), {});
  if (found.sites.empty()) {
    const std::string why = found.errors.empty() ? "" : " (" + found.errors.front() + ")";
    throw std::runtime_error("No testable sites found in " + dir + why);
  }
  logLine(logPath, "[" + nowString() + "] nginxwatch started, watching " + dir + ": " +
                       std::to_string(found.sites.size()) + " endpoint(s), DOWN after " +
                       std::to_string(failsNeeded) + " failed round(s)");
  if (!emailOn) logLine(logPath, "Email is disabled; events will be logged only.");
  else if (!cfgGet(cfg, "smtp_user").empty() && smtpPassword(cfg).empty())
    logLine(logPath, "[" + nowString() + "] WARNING smtp_user is set but no SMTP password was "
                     "provided (SMTP_PASS or smtp_pass); alert emails will probably fail");

  std::set<std::string> reported;
  std::set<Site> previousSites = found.sites;
  bool firstRound = true;
  while (!stopRequested) {
    try {
      if (!firstRound) {
        try {
          found = scanNginxDir(dir, suffix, ignoreList(cfg), found.files);
        } catch (const std::exception& e) {
          // The directory itself is unreadable: keep checking the last known endpoints.
          found.errors = {sanitizeText(e.what()) + " (still checking the last known sites)"};
          found.notes.clear();
        }
      }
      logDiscoveryMessages(found, reported, logPath);
      if (!firstRound) logDiscoveryChanges(previousSites, found.sites, states, logPath);
      firstRound = false;
      previousSites = found.sites;
      for (auto it = states.begin(); it != states.end();) {
        if (!found.sites.count(it->first)) { pending.erase(it->first); it = states.erase(it); }
        else ++it;
      }

      // After one failed submission this round, later alerts wait for the next round, so an
      // SMTP or network outage cannot stall every check behind repeated 30 s timeouts.
      bool smtpFailedThisRound = false;
      for (const auto& site : found.sites) {
        if (stopRequested) break;
        const Result local = useLocal ? httpCheck(site, true, cfg) : Result{};
        const Result pub = usePublic ? httpCheck(site, false, cfg) : Result{};
        if (stopRequested) break;  // an interrupted check is not a failed check
        State& st = states[site];
        const Event ev = updateState(st, isHealthy(local, pub, useLocal, usePublic), failsNeeded);
        if (ev != Event::None) {
          PendingAlert alert = recordEvent(ev, site, st, local, pub, useLocal, usePublic,
                                           failsNeeded, logPath);
          // A new transition supersedes an undelivered alert, so stale alerts aren't sent.
          if (emailOn) pending[site] = alert;
        }
        auto it = pending.find(site);
        if (it == pending.end() || smtpFailedThisRound) continue;
        if (deliverAlert(it->second, site, cfg, logPath)) pending.erase(it);
        else smtpFailedThisRound = true;
      }
    } catch (const std::exception& e) {
      logLine(logPath, "[" + nowString() + "] ERROR " + sanitizeText(e.what()));
    }
    for (int tick = 0; tick < interval * 10 && !stopRequested; ++tick)
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  if (!pending.empty())
    logLine(logPath, "[" + nowString() + "] " + std::to_string(pending.size()) +
                         " undelivered alert(s) discarded at shutdown");
  logLine(logPath, "[" + nowString() + "] nginxwatch stopped");
}
