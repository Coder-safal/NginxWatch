#include "nginxwatch.hpp"

// Submits one message over SMTP with mandatory TLS. Returns true only when the server
// accepted the message; otherwise *error (when given) explains why. Never includes the password.
bool sendEmail(const Config& cfg, const std::string& subject, const std::string& body,
               std::string* error) {
  auto fail = [&](const std::string& why) {
    if (error) *error = why;
    return false;
  };
  if (!emailConfigured(cfg))
    return fail("email not configured (smtp_url, mail_from/smtp_user and mail_to required)");
  const std::string url = cfgGet(cfg, "smtp_url");
  const bool starttls = cfgInt(cfg, "smtp_starttls", 0) != 0;
  if (url.compare(0, 8, "smtps://") != 0 && !(url.compare(0, 7, "smtp://") == 0 && starttls))
    return fail("email requires smtps:// or smtp:// with smtp_starttls = 1");
  const std::string from = cfgGet(cfg, "mail_from", cfgGet(cfg, "smtp_user"));
  const std::string to = cfgGet(cfg, "mail_to");
  if ((from + to + subject).find_first_of("\r\n") != std::string::npos)
    return fail("invalid newline in email header");
  const std::string pass = smtpPassword(cfg);
  MailBody mail{buildMailText(from, to, subject, body, rfc5322Date(std::time(nullptr)),
                              makeMessageId(from)), 0};
  CurlEasy c(curl_easy_init());
  if (!c) return fail("curl init failed");
  CurlList rcpt(curl_slist_append(nullptr, ("<" + to + ">").c_str()));
  if (!rcpt) return fail("curl recipient allocation failed");
  curl_easy_setopt(c.get(), CURLOPT_URL, url.c_str());
  curl_easy_setopt(c.get(), CURLOPT_PROTOCOLS_STR, "smtp,smtps");
  const std::string user = cfgGet(cfg, "smtp_user");
  if (!user.empty()) {
    curl_easy_setopt(c.get(), CURLOPT_USERNAME, user.c_str());
    curl_easy_setopt(c.get(), CURLOPT_PASSWORD, pass.c_str());
  }
  curl_easy_setopt(c.get(), CURLOPT_MAIL_FROM, ("<" + from + ">").c_str());
  curl_easy_setopt(c.get(), CURLOPT_MAIL_RCPT, rcpt.get());
  curl_easy_setopt(c.get(), CURLOPT_READFUNCTION, readMailChunk);
  curl_easy_setopt(c.get(), CURLOPT_READDATA, &mail);
  curl_easy_setopt(c.get(), CURLOPT_UPLOAD, 1L);
  curl_easy_setopt(c.get(), CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c.get(), CURLOPT_CONNECTTIMEOUT, 15L);
  curl_easy_setopt(c.get(), CURLOPT_TIMEOUT, 30L);
  curl_easy_setopt(c.get(), CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(c.get(), CURLOPT_XFERINFOFUNCTION, abortOnStop);
  curl_easy_setopt(c.get(), CURLOPT_PROXY, "");
  curl_easy_setopt(c.get(), CURLOPT_USE_SSL, static_cast<long>(CURLUSESSL_ALL));
  const std::string ca = cfgGet(cfg, "smtp_ca_file");
  if (!ca.empty()) curl_easy_setopt(c.get(), CURLOPT_CAINFO, ca.c_str());
  char detail[CURL_ERROR_SIZE] = {};
  curl_easy_setopt(c.get(), CURLOPT_ERRORBUFFER, detail);
  const CURLcode code = curl_easy_perform(c.get());
  if (code == CURLE_OK) return true;
  if (code == CURLE_ABORTED_BY_CALLBACK) return fail("interrupted by shutdown");
  return fail(sanitizeText(detail[0] ? std::string(curl_easy_strerror(code)) + ": " + detail
                                     : std::string(curl_easy_strerror(code))));
}
