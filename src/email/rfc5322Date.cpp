#include "nginxwatch.hpp"

// Formats a time as an RFC 5322 Date header value, e.g. "Sun, 13 Dec 2026 20:48:14 +0545".
// Day and month names are written explicitly so the result never depends on the locale.
std::string rfc5322Date(std::time_t t) {
  static const char* const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  std::tm tm{};
  if (!localtime_r(&t, &tm)) return "Thu, 01 Jan 1970 00:00:00 +0000";
  char rest[32];
  if (std::strftime(rest, sizeof(rest), "%H:%M:%S %z", &tm) == 0) return "Thu, 01 Jan 1970 00:00:00 +0000";
  char buf[64];
  (void)std::snprintf(buf, sizeof(buf), "%s, %02d %s %04d %s", days[tm.tm_wday % 7], tm.tm_mday,
                months[tm.tm_mon % 12], tm.tm_year + 1900, rest);
  return buf;
}
