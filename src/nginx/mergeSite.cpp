#include "nginxwatch.hpp"

// Adds an endpoint, combining it with an existing endpoint for the same host, port and scheme.
void mergeSite(std::set<Site>& sites, const Site& site) {
  const auto it = sites.find(site);
  if (it == sites.end()) { sites.insert(site); return; }
  Site merged = *it;
  merged.address = preferAddress(it->address, site.address);
  sites.erase(it);
  sites.insert(merged);
}
