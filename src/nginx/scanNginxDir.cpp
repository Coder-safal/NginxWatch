#include "nginxwatch.hpp"

namespace {

constexpr std::uintmax_t kMaxConfigBytes = std::uintmax_t{4} * 1024 * 1024;

bool endsWith(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

// Reads the files directly inside dir the way nginx's "include dir/*" would: hidden files are
// skipped, and when suffix is set (e.g. ".conf" for conf.d) only matching names are read.
// A file that cannot be read or parsed is reported in errors and, when previous holds an
// earlier copy of it, its earlier endpoints stay monitored. Throws only when dir itself
// cannot be listed.
Discovery scanNginxDir(const std::string& dir, const std::string& suffix,
                       const std::set<std::string>& ignore,
                       const std::map<std::string, std::vector<Site>>& previous) {
  std::vector<fs::directory_entry> entries;
  std::error_code ec;
  fs::directory_iterator it(dir, ec);
  if (ec) throw std::runtime_error("Cannot read nginx_dir " + dir + ": " + ec.message());
  for (const fs::directory_iterator end; it != end; it.increment(ec)) {
    if (ec) throw std::runtime_error("Cannot read nginx_dir " + dir + ": " + ec.message());
    entries.push_back(*it);
  }
  if (ec) throw std::runtime_error("Cannot read nginx_dir " + dir + ": " + ec.message());
  std::sort(entries.begin(), entries.end(),
            [](const fs::directory_entry& a, const fs::directory_entry& b) { return a.path() < b.path(); });

  Discovery out;
  for (const auto& entry : entries) {
    const std::string name = entry.path().filename().string();
    if (name.empty() || name[0] == '.') continue;
    if (!suffix.empty() && !endsWith(name, suffix)) continue;
    const std::string path = entry.path().string();
    std::error_code statError;
    const auto status = fs::status(entry.path(), statError);  // follows symlinks
    std::string problem;
    if (statError) {
      problem = fs::is_symlink(fs::symlink_status(entry.path(), ec))
                    ? "broken symlink (" + statError.message() + ")"
                    : statError.message();
    } else if (!fs::is_regular_file(status)) {
      continue;  // directories and special files are not site definitions
    } else {
      const auto size = fs::file_size(entry.path(), statError);
      if (statError) problem = statError.message();
      else if (size > kMaxConfigBytes) problem = "file is larger than 4 MiB; not an nginx site file?";
    }
    if (problem.empty()) {
      try {
        std::vector<std::string> notes;
        out.files[path] = parseSites(readFile(entry.path()), &notes);
        for (const auto& note : notes) out.notes.push_back(path + ": " + sanitizeText(note));
        continue;
      } catch (const std::exception& e) {
        problem = e.what();
      }
    }
    std::string message = path + ": " + sanitizeText(problem);
    const auto old = previous.find(path);
    if (old != previous.end()) {
      out.files[path] = old->second;
      message += " (still checking " + std::to_string(old->second.size()) +
                 " endpoint(s) from the last readable version)";
    }
    out.errors.push_back(message);
  }
  for (const auto& file : out.files)
    for (const auto& site : file.second)
      if (!ignore.count(site.host)) mergeSite(out.sites, site);
  return out;
}
