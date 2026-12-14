#include "nginxwatch.hpp"

namespace {

int parsePort(const std::string& value, const std::string& original) {
  if (!allDigits(value)) throw std::runtime_error("Unsupported nginx listen: " + original);
  int port = 0;
  try { port = std::stoi(value); }
  catch (const std::exception&) { throw std::runtime_error("Invalid nginx port: " + value); }
  if (port < 1 || port > 65535) throw std::runtime_error("Invalid nginx port: " + value);
  return port;
}

bool isIpLiteral(const std::string& s) {
  unsigned char bytes[16];
  return inet_pton(AF_INET, s.c_str(), bytes) == 1 || inet_pton(AF_INET6, s.c_str(), bytes) == 1;
}

}  // namespace

// Parses the arguments of an nginx listen directive (without the word "listen").
// Supported: port, address:port, address, [ipv6]:port, [ipv6], *:port and unix: sockets.
Listen parseListen(const std::vector<std::string>& args) {
  if (args.empty()) throw std::runtime_error("Empty nginx listen directive");
  const std::string& spec = args.front();
  if (spec.empty()) throw std::runtime_error("Empty nginx listen address");
  Listen out;
  if (spec.compare(0, 5, "unix:") == 0) return out;  // Unix sockets are not reachable over TCP

  std::string host;
  if (spec.front() == '[') {
    const auto close = spec.find(']');
    if (close == std::string::npos) throw std::runtime_error("Unsupported nginx listen: " + spec);
    host = spec.substr(1, close - 1);
    const std::string rest = spec.substr(close + 1);
    if (rest.empty()) out.port = 80;
    else if (rest[0] == ':') out.port = parsePort(rest.substr(1), spec);
    else throw std::runtime_error("Unsupported nginx listen: " + spec);
  } else if (allDigits(spec)) {
    out.port = parsePort(spec, spec);
  } else {
    const auto colon = spec.rfind(':');
    if (colon == std::string::npos) {
      host = spec;  // address-only listens use nginx's default HTTP port
      out.port = 80;
    } else {
      host = spec.substr(0, colon);
      out.port = parsePort(spec.substr(colon + 1), spec);
    }
  }

  bool dualStack = false;
  for (size_t i = 1; i < args.size(); ++i) {
    const std::string& option = args[i];
    if (option == "ssl") out.ssl = true;
    else if (option == "ipv6only=off") dualStack = true;
    else if (option == "quic") return Listen{};  // HTTP/3 is not a TCP HTTP listener
    else if (option == "proxy_protocol") {
      // nginx expects a PROXY protocol header first and rejects plain HTTP requests.
      Listen skipped;
      skipped.skipped = "proxy_protocol listener on port " + std::to_string(out.port) +
                        " cannot be checked with plain HTTP and was skipped";
      return skipped;
    }
  }

  if (host.empty() || host == "*" || host == "0.0.0.0") {
    out.address = "";
  } else if (host == "::") {
    // [::] listens on IPv6 only unless ipv6only=off is given.
    out.address = dualStack ? "" : "::";
  } else if (isIpLiteral(host)) {
    out.address = host;
  } else {
    if (host.find_first_of(" \t\r\n") != std::string::npos)
      throw std::runtime_error("Unsupported nginx listen: " + spec);
    out.address = "";  // host names (e.g. localhost) fall back to local_address
  }
  return out;
}
