#pragma once

#include <curl/curl.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <arpa/inet.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <csignal>
#include <signal.h>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using Config = std::map<std::string, std::string>;

// One monitored endpoint. Identity (ordering) is host, port and scheme only.
struct Site {
  std::string host;
  int port = 80;
  bool https = false;
  // Where local checks connect: "" = local_address, "::" = IPv6 wildcard listener,
  // otherwise the literal IP address nginx is bound to.
  std::string address;
  bool operator<(const Site& o) const;
};

// One parsed nginx listen directive. port 0 means "not a checkable HTTP(S) TCP listener".
struct Listen {
  int port = 0;
  bool ssl = false;
  std::string address;
  std::string skipped;  // why the listener cannot be checked, when worth reporting
};

// Result of scanning nginx_dir. Problems in one file never hide the others.
struct Discovery {
  std::set<Site> sites;                              // after merging and ignore list
  std::map<std::string, std::vector<Site>> files;    // parsed endpoints per file path
  std::vector<std::string> errors;                   // unreadable or unparsable files
  std::vector<std::string> notes;                    // supported-but-noteworthy constructs
};

struct Result {
  bool ok = false;
  long status = 0;
  int ms = 0;
  std::string error;
  std::string address;  // local checks: the address actually connected to
};

// Owning wrappers so libcurl resources are released on every path, including exceptions.
struct CurlEasyDeleter { void operator()(CURL* c) const { curl_easy_cleanup(c); } };
struct CurlListDeleter { void operator()(curl_slist* l) const { curl_slist_free_all(l); } };
using CurlEasy = std::unique_ptr<CURL, CurlEasyDeleter>;
using CurlList = std::unique_ptr<curl_slist, CurlListDeleter>;

struct State {
  bool isDown = false;
  int fails = 0;
  std::time_t downSince = 0;  // time of the first failed round of the current outage
};

enum class Event { None, WentDown, Recovered };


// An alert waiting for successful SMTP submission. Built once when the transition happens.
struct PendingAlert {
  Event event = Event::None;
  std::string subject;
  std::string body;
  int attempts = 0;
};

struct MailBody {
  std::string data;
  size_t pos = 0;
};
extern volatile std::sig_atomic_t stopRequested;

std::string trim(const std::string& s);
std::vector<std::string> split(const std::string& s, char sep);
bool allDigits(const std::string& s);
std::string nowString();
std::string timeString(std::time_t t);
std::string readFile(const fs::path& p);
void logLine(const std::string& logPath, const std::string& line);
std::string toCrlf(const std::string& s);
Config loadConfig(const std::string& path);
std::string cfgGet(const Config& c, const std::string& key, const std::string& def = "");
int cfgInt(const Config& c, const std::string& key, int def);
std::string smtpPassword(const Config& c);
std::string siteKey(const Site& s);
std::string buildUrl(const Site& s);
size_t discardBody(char*, size_t size, size_t n, void*);
Result httpCheck(const Site& s, bool viaLocalhost, const Config& cfg);
std::string localConnectAddress(const Site& s, const std::string& localAddress);
int abortOnStop(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t);
std::string describe(const Result& r);
bool isHealthy(const Result& local, const Result& pub, bool useLocal, bool usePublic);
size_t readMailChunk(char* ptr, size_t size, size_t nmemb, void* userp);
std::string buildMailText(const std::string& from, const std::string& to,
                          const std::string& subject, const std::string& body,
                          const std::string& date, const std::string& messageId);
std::string rfc5322Date(std::time_t t);
std::string makeMessageId(const std::string& from);
bool emailConfigured(const Config& cfg);
bool isEmailAddress(const std::string& s);
bool sendEmail(const Config& cfg, const std::string& subject, const std::string& body,
               std::string* error = nullptr);
Event updateState(State& st, bool healthy, int failsNeeded);
std::string buildAlertBody(const Site& s, const Result& local, const Result& pub,
                           bool useLocal, bool usePublic);
PendingAlert recordEvent(Event ev, const Site& s, const State& st, const Result& local,
                         const Result& pub, bool useLocal, bool usePublic, int failsNeeded,
                         const std::string& logPath);
bool deliverAlert(PendingAlert& alert, const Site& s, const Config& cfg, const std::string& logPath);
void logDiscoveryChanges(const std::set<Site>& before, const std::set<Site>& after,
                         const std::map<Site, State>& states, const std::string& logPath);
std::set<std::string> ignoreList(const Config& cfg);
int runOnce(const Config& cfg);
void runForever(const Config& cfg);
int runTestEmail(const Config& cfg);
void printUsage(std::ostream& out);
void installSignalHandlers();
std::vector<std::string> tokenizeNginx(const std::string& text);
bool isTestableName(const std::string& name);
std::vector<Site> parseSites(const std::string& text, std::vector<std::string>* notes = nullptr);
std::string preferAddress(const std::string& a, const std::string& b);
void mergeSite(std::set<Site>& sites, const Site& site);
Discovery scanNginxDir(const std::string& dir, const std::string& suffix,
                       const std::set<std::string>& ignore,
                       const std::map<std::string, std::vector<Site>>& previous);
std::string sanitizeText(const std::string& s);
void validateConfig(const Config& cfg);
void requestStop(int);

Listen parseListen(const std::vector<std::string>& args);
