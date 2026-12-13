#include "nginxwatch.hpp"

// Local time with its UTC offset, e.g. "2026-12-13 20:48:14 +0545".
std::string timeString(std::time_t t) {
  std::tm tm{};
  char buf[40];
  if (!localtime_r(&t, &tm) || std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S %z", &tm) == 0)
    return std::to_string(static_cast<long long>(t));
  return buf;
}
