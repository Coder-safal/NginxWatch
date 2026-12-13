#include "nginxwatch.hpp"

// Reads "key = value" lines. Errors name the file, line and setting so they can be fixed
// without guessing. A password stored in a file that other users can read produces a warning.
Config loadConfig(const std::string& path) {
  Config cfg;
  std::string text = readFile(path);
  if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);  // UTF-8 byte order mark
  std::istringstream f(text);
  const std::set<std::string> allowed = {
    "nginx_dir", "nginx_file_suffix", "interval_sec", "fails_before_down", "timeout_sec", "check_local",
    "check_public", "local_address", "health_path", "http_ca_file", "ignore", "log_file",
    "smtp_url", "smtp_user", "smtp_pass", "mail_from", "mail_to", "smtp_starttls",
    "smtp_ca_file"
  };
  std::map<std::string, int> seenAt;
  std::string line;
  int number = 0;
  while (std::getline(f, line)) {
    ++number;
    const std::string where = path + ":" + std::to_string(number);
    line = trim(line);
    if (line.empty() || line[0] == '#') continue;
    const auto eq = line.find('=');
    if (eq == std::string::npos)
      throw std::runtime_error("Invalid setting at " + where + ": expected key = value");
    const std::string key = trim(line.substr(0, eq));
    if (!allowed.count(key))
      throw std::runtime_error("Unknown setting at " + where + ": " + sanitizeText(key));
    if (seenAt.count(key))
      throw std::runtime_error("Duplicate setting at " + where + ": " + key + " (first set on line " +
                               std::to_string(seenAt[key]) + ")");
    std::string value = trim(line.substr(eq + 1));
    if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
        value.back() == value.front())
      throw std::runtime_error("Quoted value at " + where + ": write " + key +
                               " without quotes; values are used exactly as written");
    seenAt[key] = number;
    cfg[key] = value;
  }
  struct stat info{};
  if (!cfgGet(cfg, "smtp_pass").empty() && ::stat(path.c_str(), &info) == 0 &&
      (info.st_mode & S_IROTH))
    std::cerr << "nginxwatch: WARNING " << path << " contains smtp_pass and can be read by every "
              << "user on this machine; run chmod 600 on it or set SMTP_PASS in the environment\n";
  return cfg;
}
