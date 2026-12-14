#include "nginxwatch.hpp"

// Logs endpoints that appeared or disappeared since the previous round.
void logDiscoveryChanges(const std::set<Site>& before, const std::set<Site>& after,
                         const std::map<Site, State>& states, const std::string& logPath) {
  std::string added, removed;
  for (const auto& site : after)
    if (!before.count(site)) added += "\n  " + siteKey(site);
  for (const auto& site : before) {
    if (after.count(site)) continue;
    const auto st = states.find(site);
    removed += "\n  " + siteKey(site) + (st != states.end() && st->second.isDown ? " (was DOWN)" : "");
  }
  if (!added.empty()) logLine(logPath, "[" + nowString() + "] now checking:" + added);
  if (!removed.empty()) logLine(logPath, "[" + nowString() + "] no longer checking:" + removed);
}
