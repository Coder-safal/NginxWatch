#include "nginxwatch.hpp"

// Replaces control characters in untrusted text (peer certificate names, nginx values,
// server responses) so they cannot forge extra log lines or email lines.
std::string sanitizeText(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) out += (c < 0x20 || c == 0x7f) ? '?' : static_cast<char>(c);
  return out;
}
