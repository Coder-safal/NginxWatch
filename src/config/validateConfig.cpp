#include "nginxwatch.hpp"

namespace {
bool hasControl(const std::string& s) {
  return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

void requireReadableFile(const Config& cfg, const char* key) {
  const std::string path = cfgGet(cfg, key);
  if (path.empty()) return;
  std::error_code ec;
  if (!fs::is_regular_file(path, ec) || ::access(path.c_str(), R_OK) != 0)
    throw std::runtime_error(std::string(key) + " is not a readable file: " + sanitizeText(path));
}
}  // namespace

void validateConfig(const Config& cfg) {
  for (const auto& key : {"interval_sec", "fails_before_down", "timeout_sec"}) {
    const int v = cfgInt(cfg, key, 1);
    if (v < 1 || v > 86400) throw std::runtime_error(std::string(key) + " must be 1..86400");
  }
  for (const auto& key : {"check_local", "check_public", "smtp_starttls"}) {
    const int v = cfgInt(cfg, key, 0);
    if (v != 0 && v != 1) throw std::runtime_error(std::string(key) + " must be 0 or 1");
  }
  if (!cfgInt(cfg, "check_local", 1) && !cfgInt(cfg, "check_public", 1))
    throw std::runtime_error("Enable check_local or check_public");
  const std::string path = cfgGet(cfg, "health_path", "/");
  if (path.empty() || path[0] != '/' || hasControl(path) ||
      path.find_first_of(" #") != std::string::npos)
    throw std::runtime_error("health_path must start with / and contain no spaces, '#' or control characters");
  const std::string address = cfgGet(cfg, "local_address", "127.0.0.1");
  unsigned char bytes[16];
  if (inet_pton(AF_INET, address.c_str(), bytes) != 1 &&
      inet_pton(AF_INET6, address.c_str(), bytes) != 1)
    throw std::runtime_error("local_address must be a literal IPv4 or IPv6 address (without brackets)");
  for (const auto& key : {"nginx_dir", "log_file"})
    if (cfg.count(key) && cfg.at(key).empty()) throw std::runtime_error(std::string(key) + " cannot be empty");
  const std::string suffix = cfgGet(cfg, "nginx_file_suffix");
  if (hasControl(suffix) || suffix.find_first_of("/ ") != std::string::npos)
    throw std::runtime_error("nginx_file_suffix cannot contain '/', spaces or control characters");
  requireReadableFile(cfg, "http_ca_file");
  const std::string url = cfgGet(cfg, "smtp_url");
  if (!url.empty() || !cfgGet(cfg, "mail_to").empty()) {
    if (!emailConfigured(cfg)) throw std::runtime_error("Incomplete email configuration");
    if (url.compare(0, 8, "smtps://") != 0 &&
        !(url.compare(0, 7, "smtp://") == 0 && cfgInt(cfg, "smtp_starttls", 0)))
      throw std::runtime_error("SMTP requires TLS: use smtps:// or smtp_starttls = 1");
    const std::string authority = url.substr(url.find("://") + 3, url.find('/', url.find("://") + 3) -
                                                                      (url.find("://") + 3));
    if (authority.empty() || hasControl(url) || url.find(' ') != std::string::npos)
      throw std::runtime_error("smtp_url must name a server, for example smtps://smtp.example.com:465");
    if (authority.find('@') != std::string::npos)
      throw std::runtime_error("smtp_url must not contain a user name or password; use smtp_user and SMTP_PASS");
    if (!isEmailAddress(cfgGet(cfg, "mail_to")))
      throw std::runtime_error("mail_to must be one address such as you@example.com");
    if (!isEmailAddress(cfgGet(cfg, "mail_from", cfgGet(cfg, "smtp_user"))))
      throw std::runtime_error(cfg.count("mail_from") ? "mail_from must be an address such as monitor@example.com"
                                                      : "Set mail_from: smtp_user is not an email address");
    if (hasControl(cfgGet(cfg, "smtp_user")))
      throw std::runtime_error("smtp_user cannot contain control characters");
    requireReadableFile(cfg, "smtp_ca_file");
  }
}
