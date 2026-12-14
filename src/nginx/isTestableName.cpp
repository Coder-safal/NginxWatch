#include "nginxwatch.hpp"

bool isTestableName(const std::string& name) {
  if (name.empty() || name.size() > 253 || name == "_" || name == "localhost") return false;
  // Literal DNS names and IPv4 addresses only. Skip wildcards, variables and regexes.
  if (!std::isalnum(static_cast<unsigned char>(name.front()))) return false;
  // Names made only of digits and dots must be real dotted IPv4 addresses; otherwise the
  // resolver would read "12345" or "1.2.3" as shorthand for a different address.
  if (name.find_first_not_of("0123456789.") == std::string::npos) {
    unsigned char bytes[4];
    return inet_pton(AF_INET, name.c_str(), bytes) == 1;
  }
  std::string label;
  for (char c : name) {
    if (c == '.') {
      if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') return false;
      label.clear();
    } else if (std::isalnum(static_cast<unsigned char>(c)) || c == '-') label += c;
    else return false;
  }
  return label.empty() ? name.back() == '.' :
      label.size() <= 63 && label.front() != '-' && label.back() != '-';
}
