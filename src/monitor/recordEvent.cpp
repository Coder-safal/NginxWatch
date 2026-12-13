#include "nginxwatch.hpp"

// Logs a state transition once and returns the alert to deliver by email.
PendingAlert recordEvent(Event ev, const Site& s, const State& st, const Result& local,
                         const Result& pub, bool useLocal, bool usePublic, int failsNeeded,
                         const std::string& logPath) {
  PendingAlert alert;
  alert.event = ev;
  if (ev == Event::None) return alert;
  const bool down = ev == Event::WentDown;
  const std::string label = down ? "DOWN" : "RECOVERED";
  alert.subject = label + ": " + siteKey(s);
  alert.body = buildAlertBody(s, local, pub, useLocal, usePublic);
  if (down) {
    alert.body += "Failed rounds: " + std::to_string(failsNeeded) + " in a row\n" +
                  "Failing since: " + timeString(st.downSince) + "\n";
  } else {
    const long long minutes = st.downSince ? (std::time(nullptr) - st.downSince) / 60 : 0;
    alert.body += "Was down for about " + std::to_string(minutes) + " minute(s).\n";
  }
  logLine(logPath, "[" + nowString() + "] " + label + " " + siteKey(s) + "\n" + alert.body);
  return alert;
}
