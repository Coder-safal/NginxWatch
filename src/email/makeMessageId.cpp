#include "nginxwatch.hpp"

// Creates a unique Message-ID using the sender's domain, e.g. <1765638494.4242.1.9f3c@example.com>.
std::string makeMessageId(const std::string& from) {
  static unsigned long counter = 0;
  static std::mt19937_64 random{std::random_device{}()};
  const auto at = from.rfind('@');
  std::string domain = at == std::string::npos ? "" : from.substr(at + 1);
  if (domain.empty()) domain = "nginxwatch.invalid";
  std::ostringstream id;
  id << '<' << std::time(nullptr) << '.' << getpid() << '.' << ++counter << '.' << std::hex
     << random() << '@' << domain << '>';
  return id.str();
}
