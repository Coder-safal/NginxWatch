#include "nginxwatch.hpp"

namespace {

bool isNginxSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

// nginx converts these escapes and keeps every other backslash sequence verbatim.
void appendEscape(std::string& word, char next) {
  switch (next) {
    case '"': case '\'': case '\\': word += next; break;
    case 't': word += '\t'; break;
    case 'r': word += '\r'; break;
    case 'n': word += '\n'; break;
    default: word += '\\'; word += next;
  }
}

}  // namespace

// Follows nginx's own token rules (ngx_conf_read_token): '#', quotes and '}' are special
// only where a new token starts; inside a word they are ordinary characters.
// Values are returned as "v:<text>"; ";", "{" and "}" are returned as themselves.
std::vector<std::string> tokenizeNginx(const std::string& text) {
  std::vector<std::string> out;
  const size_t n = text.size();
  size_t i = 0;
  while (i < n) {
    const char c = text[i];
    if (isNginxSpace(c)) { ++i; continue; }
    if (c == ';' || c == '{' || c == '}') { out.emplace_back(1, c); ++i; continue; }
    if (c == '#') {
      while (i < n && text[i] != '\n') ++i;
      continue;
    }
    std::string word;
    if (c == '"' || c == '\'') {
      const char quote = c;
      bool closed = false;
      ++i;
      while (i < n) {
        const char d = text[i++];
        if (d == '\\') {
          if (i == n) break;
          appendEscape(word, text[i++]);
        } else if (d == quote) {
          closed = true;
          break;
        } else {
          word += d;
        }
      }
      if (!closed) throw std::runtime_error("Unclosed nginx quote");
      if (i < n && !isNginxSpace(text[i]) && text[i] != ';' && text[i] != '{' &&
          text[i] != '}' && text[i] != ')')
        throw std::runtime_error("Unexpected character after nginx quoted string");
      out.push_back("v:" + word);
      continue;
    }
    bool afterDollar = false;
    while (i < n) {
      const char d = text[i];
      if (d == '\\') {
        if (i + 1 == n) throw std::runtime_error("Incomplete nginx escape");
        appendEscape(word, text[i + 1]);
        i += 2;
        afterDollar = false;
        continue;
      }
      if (d == '{' && afterDollar) {  // ${name} variable syntax
        word += d;
        ++i;
        afterDollar = false;
        continue;
      }
      if (isNginxSpace(d) || d == ';' || d == '{') break;
      word += d;
      afterDollar = d == '$';
      ++i;
    }
    out.push_back("v:" + word);
  }
  return out;
}
