#include "nginxwatch.hpp"

// Writes one entry to standard output and appends it to the log file. A log file problem
// (disk full, permissions) is reported once on stderr and never stops monitoring or alerts.
void logLine(const std::string& logPath, const std::string& line) {
  static bool failing = false;
  std::cout << line << '\n' << std::flush;
  errno = 0;
  std::ofstream f(logPath, std::ios::app);
  if (f && (f << line << '\n') && f.flush()) {
    if (failing) std::cerr << "nginxwatch: log file " << logPath << " is writable again\n";
    failing = false;
    return;
  }
  if (!failing) {
    const std::string reason = errno ? std::strerror(errno) : "write failed";
    std::cerr << "WARNING cannot write log file " << logPath << ": " << reason
              << "; events are still written to standard output\n";
  }
  failing = true;
}
