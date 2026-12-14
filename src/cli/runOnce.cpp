#include "nginxwatch.hpp"

int runOnce(const Config& cfg) {
  const std::string dir = cfgGet(cfg, "nginx_dir", "/etc/nginx/sites-enabled");
  const bool useLocal = cfgInt(cfg, "check_local", 1) != 0;
  const bool usePublic = cfgInt(cfg, "check_public", 1) != 0;
  const Discovery found = scanNginxDir(dir, cfgGet(cfg, "nginx_file_suffix"), ignoreList(cfg), {});
  for (const auto& error : found.errors) std::cerr << "ERROR " << error << '\n';
  for (const auto& note : found.notes) std::cerr << "NOTE " << note << '\n';
  if (found.sites.empty()) throw std::runtime_error("No testable sites found in " + dir);
  std::cout << "Found " << found.sites.size() << " site(s) in " << dir << "\n\n";
  std::cout << std::left << std::setw(48) << "SITE" << std::setw(48) << "LOCAL" << "PUBLIC\n";
  int bad = 0;
  for (const auto& site : found.sites) {
    if (stopRequested) break;
    const Result local = useLocal ? httpCheck(site, true, cfg) : Result{};
    const Result pub = usePublic ? httpCheck(site, false, cfg) : Result{};
    if (!isHealthy(local, pub, useLocal, usePublic)) ++bad;
    std::cout << std::left << std::setw(48) << siteKey(site) << std::setw(48)
              << (useLocal ? describe(local) : "(skipped)")
              << (usePublic ? describe(pub) : "(skipped)") << '\n';
  }
  std::cout << '\n' << bad << " site(s) with problems\n";
  if (stopRequested) { std::cerr << "Interrupted\n"; return 2; }
  if (!found.errors.empty()) {
    std::cerr << found.errors.size() << " nginx file(s) could not be read; results are incomplete\n";
    return 2;
  }
  return bad ? 1 : 0;
}
