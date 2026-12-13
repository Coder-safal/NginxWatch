#include "nginxwatch.hpp"

// A bare address such as monitor@example.com: one '@', a non-empty local part and a domain
// with a dot or a bracketed literal, and nothing that would change the SMTP envelope or headers.
bool isEmailAddress(const std::string& s) {
  const auto at = s.find('@');
  if (at == std::string::npos || at == 0 || at + 1 >= s.size() || s.find('@', at + 1) != std::string::npos)
    return false;
  for (unsigned char c : s)
    if (c <= 0x20 || c == 0x7f || std::strchr("<>()[],;:\"\\", c)) return false;
  const std::string domain = s.substr(at + 1);
  return domain.find('.') != std::string::npos && domain.front() != '.' && domain.back() != '.' &&
         domain.find("..") == std::string::npos;
}
