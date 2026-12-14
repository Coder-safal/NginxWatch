#include "nginxwatch.hpp"

std::string describe(const Result& r) {
  const std::string via = r.address.empty() ? "" : " via " + r.address;
  if (!r.ok) return "FAIL " + r.error + via;
  return "OK " + std::to_string(r.status) + " (" + std::to_string(r.ms) + "ms)" + via;
}
