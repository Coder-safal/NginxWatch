#include "nginxwatch.hpp"

namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
  return s;
}

std::string joinNames(const std::vector<std::string>& names) {
  std::string out;
  for (const auto& name : names) out += (out.empty() ? "" : " ") + name;
  return out;
}

}  // namespace

// Finds HTTP(S) endpoints in one nginx file. Endpoints with the same host, port and
// scheme are merged. Optional notes describe constructs that limit what was discovered.
std::vector<Site> parseSites(const std::string& text, std::vector<std::string>* notes) {
  const auto tokens = tokenizeNginx(text);
  struct Scope {
    std::string kind;
    std::vector<std::string> names;
    std::vector<Listen> listens;
    std::vector<std::string> skipped;
    bool hasListen = false;
    bool sslOn = false;
    bool hasInclude = false;
    bool stream = false;
  };
  std::vector<Scope> scopes(1);
  std::vector<std::string> directive;
  std::set<Site> sites;
  for (const auto& t : tokens) {
    if (t.compare(0, 2, "v:") == 0) { directive.push_back(t.substr(2)); continue; }
    if (t == "{") {
      if (directive.empty()) throw std::runtime_error("Unexpected nginx opening brace");
      Scope child;
      child.kind = directive[0];
      child.stream = scopes.back().stream || child.kind == "stream" || child.kind == "mail";
      scopes.push_back(child);
    } else if (t == ";") {
      auto& scope = scopes.back();
      if (!scope.stream && scope.kind == "server" && !directive.empty()) {
        const std::vector<std::string> args(directive.begin() + 1, directive.end());
        const std::string& name = directive[0];
        if (name == "listen") {
          scope.hasListen = true;
          const Listen listen = parseListen(args);
          if (listen.port) scope.listens.push_back(listen);
          else if (!listen.skipped.empty()) scope.skipped.push_back(listen.skipped);
        } else if (name == "server_name") {
          for (const auto& value : args) {
            const std::string host = lower(value);
            if (isTestableName(host)) scope.names.push_back(host);
          }
        } else if (name == "ssl" && args.size() == 1 && lower(args[0]) == "on") {
          scope.sslOn = true;  // legacy directive: every listener of this server uses TLS
        } else if (name == "include") {
          scope.hasInclude = true;
        }
      }
    } else if (t == "}") {
      if (scopes.size() == 1 || !directive.empty())
        throw std::runtime_error("Unexpected nginx closing brace or missing semicolon");
      auto scope = scopes.back();
      scopes.pop_back();
      if (!scope.stream && scope.kind == "server" && !scope.names.empty()) {
        if (!scope.hasListen) scope.listens.push_back(Listen{80, false, "", ""});
        for (const auto& name : scope.names)
          for (const auto& listen : scope.listens)
            mergeSite(sites, Site{name, listen.port, listen.ssl || scope.sslOn, listen.address});
        if (notes) {
          for (const auto& reason : scope.skipped)
            notes->push_back("server " + joinNames(scope.names) + ": " + reason);
          if (scope.hasInclude)
            notes->push_back("server " + joinNames(scope.names) +
                             ": uses include; listen or server_name directives inside included "
                             "files are not discovered");
        }
      }
    }
    directive.clear();
  }
  if (scopes.size() != 1 || !directive.empty())
    throw std::runtime_error("Incomplete nginx block or directive");
  return {sites.begin(), sites.end()};
}
