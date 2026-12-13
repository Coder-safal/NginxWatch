#include "nginxwatch.hpp"

Result httpCheck(const Site& s, bool viaLocalhost, const Config& cfg) {
  Result r;
  CurlEasy c(curl_easy_init());
  if (!c) { r.error = "curl init failed"; return r; }
  const std::string url = buildUrl(s) + cfgGet(cfg, "health_path", "/").substr(1);
  curl_easy_setopt(c.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(c.get(), CURLOPT_TIMEOUT, static_cast<long>(cfgInt(cfg, "timeout_sec", 10)));
  curl_easy_setopt(c.get(), CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c.get(), CURLOPT_FOLLOWLOCATION, 0L);
  curl_easy_setopt(c.get(), CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(c.get(), CURLOPT_USERAGENT, "nginxwatch/1.0");
  curl_easy_setopt(c.get(), CURLOPT_WRITEFUNCTION, discardBody);
  // Let SIGTERM/SIGINT interrupt a slow request instead of waiting for timeout_sec.
  curl_easy_setopt(c.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c.get(), CURLOPT_XFERINFOFUNCTION, abortOnStop);
  const std::string ca = cfgGet(cfg, "http_ca_file");
  if (!ca.empty()) curl_easy_setopt(c.get(), CURLOPT_CAINFO, ca.c_str());
  CurlList resolve;
  if (viaLocalhost) {
    r.address = localConnectAddress(s, cfgGet(cfg, "local_address", "127.0.0.1"));
    const std::string target = r.address.find(':') != std::string::npos ? "[" + r.address + "]" : r.address;
    // Pin the real host name to the local address: Host header and TLS SNI stay correct.
    const std::string rule = s.host + ":" + std::to_string(s.port) + ":" + target;
    resolve.reset(curl_slist_append(nullptr, rule.c_str()));
    if (!resolve) { r.error = "curl resolve allocation failed"; return r; }
    curl_easy_setopt(c.get(), CURLOPT_RESOLVE, resolve.get());
    // A proxy can bypass CURLOPT_RESOLVE and hide a local failure.
    curl_easy_setopt(c.get(), CURLOPT_PROXY, "");
    curl_easy_setopt(c.get(), CURLOPT_NOPROXY, "*");
  }
  char error[CURL_ERROR_SIZE] = {};
  curl_easy_setopt(c.get(), CURLOPT_ERRORBUFFER, error);
  const CURLcode code = curl_easy_perform(c.get());
  double secs = 0;
  curl_easy_getinfo(c.get(), CURLINFO_RESPONSE_CODE, &r.status);
  curl_easy_getinfo(c.get(), CURLINFO_TOTAL_TIME, &secs);
  r.ms = static_cast<int>(secs * 1000);
  if (code == CURLE_OK) {
    r.ok = r.status >= 100 && r.status < 500;
    if (!r.ok) r.error = "HTTP " + std::to_string(r.status);
  } else if (code == CURLE_ABORTED_BY_CALLBACK) {
    r.error = "interrupted by shutdown";
  } else {
    // Error text can quote the peer's certificate subject; keep it on one line.
    r.error = sanitizeText(error[0] ? error : curl_easy_strerror(code));
  }
  return r;
}
