#include "nginxwatch.hpp"

int runTestEmail(const Config& cfg) {
  std::string error;
  const bool ok = sendEmail(cfg, "nginxwatch test email",
                            "If you can read this, email alerts work.\nTime: " + nowString() + "\n",
                            &error);
  if (ok) std::cout << "Test email sent.\n";
  else std::cerr << "Test email FAILED: " << error << '\n';
  return ok ? 0 : 1;
}
