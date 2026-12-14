#include "nginxwatch.hpp"

namespace {

int rank(const std::string& address) {
  if (address.empty()) return 0;      // IPv4 or dual-stack wildcard: use local_address
  if (address == "::") return 1;      // IPv6-only wildcard
  if (address == "127.0.0.1") return 2;
  if (address == "::1") return 3;
  return 4;                           // a specific non-loopback address
}

}  // namespace

// Chooses the local connection address when one endpoint has several listen addresses.
// The order is deterministic, so discovery results never depend on file order.
std::string preferAddress(const std::string& a, const std::string& b) {
  const int ra = rank(a), rb = rank(b);
  if (ra != rb) return ra < rb ? a : b;
  return std::min(a, b);
}
