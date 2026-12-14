#include "nginxwatch.hpp"

// SIGINT and SIGTERM request a graceful stop; in-flight transfers are aborted promptly.
void installSignalHandlers() {
  struct sigaction action {};
  action.sa_handler = requestStop;
  sigemptyset(&action.sa_mask);
  action.sa_flags = 0;
  if (sigaction(SIGINT, &action, nullptr) != 0 || sigaction(SIGTERM, &action, nullptr) != 0)
    throw std::runtime_error(std::string("Cannot install signal handlers: ") + std::strerror(errno));
}
