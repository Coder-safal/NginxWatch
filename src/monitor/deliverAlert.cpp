#include "nginxwatch.hpp"

// Tries to submit one pending alert and logs the outcome. Returns true once delivered.
bool deliverAlert(PendingAlert& alert, const Site& s, const Config& cfg, const std::string& logPath) {
  const std::string label = alert.event == Event::WentDown ? "DOWN" : "RECOVERED";
  ++alert.attempts;
  std::string error;
  if (sendEmail(cfg, alert.subject, alert.body, &error)) {
    logLine(logPath, "[" + nowString() + "] email sent: " + label + " " + siteKey(s) +
                         (alert.attempts > 1 ? " (after " + std::to_string(alert.attempts) + " attempts)" : ""));
    return true;
  }
  logLine(logPath, "[" + nowString() + "] ERROR email for " + label + " " + siteKey(s) +
                       " failed (attempt " + std::to_string(alert.attempts) + "): " + error +
                       "; retrying next round");
  return false;
}
