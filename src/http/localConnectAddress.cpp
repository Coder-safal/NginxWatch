#include "nginxwatch.hpp"

// The address a local check connects to: the address nginx is bound to when the listen
// directive names one, otherwise the configured local_address.
std::string localConnectAddress(const Site& s, const std::string& localAddress) {
  if (s.address.empty()) return localAddress;
  if (s.address == "::") return localAddress.find(':') != std::string::npos ? localAddress : "::1";
  return s.address;
}
