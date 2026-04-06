#include "integrations/support_bundle.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <ctime>
#include <deque>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"
#include "sqlite3.h"
#include "store/store_db.h"
#include "util/archive_zip.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw::integrations {
namespace {

using namespace std::chrono;

struct ScopedSqlite {
  sqlite3* db = nullptr;
  ~ScopedSqlite() {
    if (db) sqlite3_close(db);
  }
};

std::string NowIsoUtc() {
  const auto now = system_clock::now();
  const auto now_t = system_clock::to_time_t(now);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &now_t);
#else
  gmtime_r(&now_t, &tm);
#endif
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
  const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
  char out[40];
  snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
  return out;
}

std::string NowIsoUtcForPath() {
  const auto now = system_clock::now();
  const auto now_t = system_clock::to_time_t(now);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &now_t);
#else
  gmtime_r(&now_t, &tm);
#endif
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);
  return std::string(buf) + "Z";
}

bool OpenSqlite(const std::filesystem::path& path, int flags, sqlite3** out,
                std::string* error) {
  if (!out) {
    if (error) *error = "sqlite output is null";
    return false;
  }
  *out = nullptr;
  const int rc = sqlite3_open_v2(path.string().c_str(), out, flags, nullptr);
  if (rc != SQLITE_OK) {
    if (error) {
      *error = *out ? sqlite3_errmsg(*out) : sqlite3_errstr(rc);
    }
    if (*out) {
      sqlite3_close(*out);
      *out = nullptr;
    }
    return false;
  }
  sqlite3_busy_timeout(*out, 2000);
  return true;
}

bool SqliteBackup(sqlite3* source, sqlite3* dest, std::string* error) {
  if (!source || !dest) {
    if (error) *error = "sqlite db is null";
    return false;
  }
  sqlite3_backup* backup = sqlite3_backup_init(dest, "main", source, "main");
  if (!backup) {
    if (error) *error = sqlite3_errmsg(dest);
    return false;
  }
  int rc = SQLITE_OK;
  do {
    rc = sqlite3_backup_step(backup, 128);
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) {
      sqlite3_sleep(100);
    }
  } while (rc == SQLITE_OK || rc == SQLITE_BUSY || rc == SQLITE_LOCKED);
  sqlite3_backup_finish(backup);
  if (rc != SQLITE_DONE) {
    if (error) *error = sqlite3_errmsg(dest);
    return false;
  }
  return true;
}

bool WriteTextFile(const std::filesystem::path& path, const std::string& data,
                   std::string* error) {
  std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (error) *error = "failed to write: " + path.string();
    return false;
  }
  out.write(data.data(), static_cast<std::streamsize>(data.size()));
  if (!out) {
    if (error) *error = "failed to write: " + path.string();
    return false;
  }
  return true;
}

std::string RedactUrlsInText(const std::string& input);

bool CopyTextFileWithRedaction(const std::filesystem::path& src,
                               const std::filesystem::path& dst,
                               bool redact,
                               std::string* error) {
  if (!redact) {
    std::error_code ec;
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing,
                               ec);
    if (ec) {
      if (error) *error = "failed to copy: " + ec.message();
      return false;
    }
    return true;
  }
  const auto bytes = aw::util::ReadFileBytes(src);
  if (!bytes) {
    if (error) *error = "failed to read: " + src.string();
    return false;
  }
  std::string payload(reinterpret_cast<const char*>(bytes->data()), bytes->size());
  payload = RedactUrlsInText(payload);
  return WriteTextFile(dst, payload, error);
}

bool CopyDirectoryRecursive(const std::filesystem::path& src,
                            const std::filesystem::path& dst,
                            std::string* error) {
  std::error_code ec;
  if (!std::filesystem::exists(src, ec)) {
    return true;
  }
  if (!std::filesystem::is_directory(src, ec)) {
    if (error) *error = "source is not a directory: " + src.string();
    return false;
  }
  std::filesystem::create_directories(dst, ec);
  if (ec) {
    if (error) *error = "failed to create dir: " + dst.string();
    return false;
  }
  for (auto it = std::filesystem::recursive_directory_iterator(src, ec);
       it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) {
      if (error) *error = "failed to read dir: " + src.string();
      return false;
    }
    const auto& entry = *it;
    const auto rel = entry.path().lexically_relative(src);
    const auto target = dst / rel;
    if (entry.is_directory(ec)) {
      std::filesystem::create_directories(target, ec);
      if (ec) {
        if (error) *error = "failed to create dir: " + target.string();
        return false;
      }
      continue;
    }
    if (!entry.is_regular_file(ec)) {
      continue;
    }
    std::filesystem::create_directories(target.parent_path(), ec);
    if (ec) {
      if (error) *error = "failed to create dir: " + target.parent_path().string();
      return false;
    }
    std::filesystem::copy_file(entry.path(), target,
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
      if (error) *error = "failed to copy file: " + entry.path().string();
      return false;
    }
  }
  return true;
}

std::optional<std::filesystem::path> FindLatestFile(const std::filesystem::path& root,
                                                    const std::string& name) {
  std::error_code ec;
  if (!std::filesystem::exists(root, ec)) {
    return std::nullopt;
  }
  std::optional<std::filesystem::path> best;
  std::filesystem::file_time_type best_time;
  for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
       it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (ec) {
      break;
    }
    const auto& entry = *it;
    if (!entry.is_regular_file(ec)) {
      continue;
    }
    if (entry.path().filename() != name) {
      continue;
    }
    const auto ts = entry.last_write_time(ec);
    if (ec) {
      continue;
    }
    if (!best || ts > best_time) {
      best = entry.path();
      best_time = ts;
    }
  }
  return best;
}

bool IsUrlTerminator(char c) {
  if (std::isspace(static_cast<unsigned char>(c))) return true;
  switch (c) {
    case '"':
    case '\'':
    case ')':
    case ']':
    case '}':
    case '>':
    case '<':
      return true;
    default:
      return false;
  }
}

std::string SanitizeUrl(std::string url) {
  const auto q = url.find('?');
  const auto h = url.find('#');
  size_t cut = std::string::npos;
  if (q != std::string::npos) cut = q;
  if (h != std::string::npos) cut = std::min(cut, h);
  if (cut != std::string::npos) {
    url.resize(cut);
  }
  return url;
}

size_t FindNextUrlStart(const std::string& input, size_t from) {
  const auto http = input.find("http://", from);
  const auto https = input.find("https://", from);
  if (http == std::string::npos) return https;
  if (https == std::string::npos) return http;
  return std::min(http, https);
}

std::string RedactUrlsInText(const std::string& input) {
  std::string out;
  size_t pos = 0;
  while (pos < input.size()) {
    const auto start = FindNextUrlStart(input, pos);
    if (start == std::string::npos) {
      out.append(input.substr(pos));
      break;
    }
    out.append(input.substr(pos, start - pos));
    size_t end = start;
    while (end < input.size() && !IsUrlTerminator(input[end])) {
      end++;
    }
    const std::string url = input.substr(start, end - start);
    out.append(SanitizeUrl(url));
    pos = end;
  }
  return out;
}

void RedactUrlsInJson(nlohmann::json* value) {
  if (!value) return;
  if (value->is_string()) {
    *value = RedactUrlsInText(value->get<std::string>());
    return;
  }
  if (value->is_array()) {
    for (auto& item : *value) {
      RedactUrlsInJson(&item);
    }
    return;
  }
  if (value->is_object()) {
    for (auto& item : value->items()) {
      RedactUrlsInJson(&item.value());
    }
  }
}

std::string RedactJsonLine(const std::string& line) {
  try {
    auto parsed = nlohmann::json::parse(line);
    RedactUrlsInJson(&parsed);
    return parsed.dump();
  } catch (...) {
    return RedactUrlsInText(line);
  }
}

bool WriteJsonFile(const std::filesystem::path& path, nlohmann::json value,
                   bool redact, std::string* error) {
  if (redact) {
    RedactUrlsInJson(&value);
  }
  std::string payload;
  try {
    payload = aw::util::DumpCanonical(value);
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return false;
  }
  return WriteTextFile(path, payload, error);
}

bool WriteActionsTail(const std::filesystem::path& src,
                      const std::filesystem::path& dst,
                      int max_lines,
                      bool redact,
                      std::string* error) {
  std::ifstream in(src, std::ios::in | std::ios::binary);
  if (!in.is_open()) {
    if (error) *error = "failed to open: " + src.string();
    return false;
  }
  if (max_lines <= 0) max_lines = 1;
  std::deque<std::string> lines;
  std::string line;
  while (std::getline(in, line)) {
    lines.push_back(line);
    if (static_cast<int>(lines.size()) > max_lines) {
      lines.pop_front();
    }
  }

  std::ofstream out(dst, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (error) *error = "failed to write: " + dst.string();
    return false;
  }
  for (const auto& entry : lines) {
    out << (redact ? RedactJsonLine(entry) : entry) << "\n";
  }
  return true;
}

bool WriteActionsFull(const std::filesystem::path& src,
                      const std::filesystem::path& dst,
                      bool redact,
                      std::string* error) {
  if (!redact) {
    std::error_code ec;
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) {
      if (error) *error = "failed to copy actions file: " + ec.message();
      return false;
    }
    return true;
  }
  std::ifstream in(src, std::ios::in | std::ios::binary);
  if (!in.is_open()) {
    if (error) *error = "failed to open: " + src.string();
    return false;
  }
  std::ofstream out(dst, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (error) *error = "failed to write: " + dst.string();
    return false;
  }
  std::string line;
  while (std::getline(in, line)) {
    out << RedactJsonLine(line) << "\n";
  }
  return true;
}

bool QueryInt64(sqlite3* db, const char* sql, int64_t* out, std::string* error) {
  if (!out) {
    if (error) *error = "query output is null";
    return false;
  }
  *out = 0;
  sqlite3_stmt* stmt = nullptr;
  const int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
  if (rc != SQLITE_OK) {
    if (error) *error = sqlite3_errmsg(db);
    return false;
  }
  const int step = sqlite3_step(stmt);
  if (step == SQLITE_ROW) {
    if (sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
      *out = sqlite3_column_int64(stmt, 0);
    }
  } else if (step != SQLITE_DONE) {
    if (error) *error = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    return false;
  }
  sqlite3_finalize(stmt);
  return true;
}

bool QueryBlockCounts(sqlite3* db, std::map<std::string, int64_t>* out,
                      std::string* error) {
  if (!out) {
    if (error) *error = "counts output is null";
    return false;
  }
  out->clear();
  const char* sql = "SELECT type, COUNT(*) FROM blocks GROUP BY type";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    if (error) *error = sqlite3_errmsg(db);
    return false;
  }
  while (true) {
    const int step = sqlite3_step(stmt);
    if (step == SQLITE_ROW) {
      const char* type = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
      const int64_t count = sqlite3_column_int64(stmt, 1);
      if (type) {
        (*out)[type] = count;
      }
      continue;
    }
    if (step == SQLITE_DONE) break;
    if (error) *error = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    return false;
  }
  sqlite3_finalize(stmt);
  return true;
}

bool QuerySchemaVersions(sqlite3* db, nlohmann::json* out, std::string* error) {
  if (!out) {
    if (error) *error = "migrations output is null";
    return false;
  }
  *out = nlohmann::json::array();
  const char* sql = "SELECT version, applied_at FROM schema_version ORDER BY version";
  sqlite3_stmt* stmt = nullptr;
  if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
    if (error) *error = sqlite3_errmsg(db);
    return false;
  }
  while (true) {
    const int step = sqlite3_step(stmt);
    if (step == SQLITE_ROW) {
      nlohmann::json row;
      row["version"] = sqlite3_column_int(stmt, 0);
      row["applied_at_ms"] = sqlite3_column_int64(stmt, 1);
      out->push_back(row);
      continue;
    }
    if (step == SQLITE_DONE) break;
    if (error) *error = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    return false;
  }
  sqlite3_finalize(stmt);
  return true;
}

}  // namespace

SupportBundleResult ExportSupportBundle(const SupportBundleParams& params) {
  SupportBundleResult result;
  try {
    SupportBundleParams effective = params;
    if (effective.actions_tail_lines <= 0) {
      effective.actions_tail_lines = 2000;
    }

    std::filesystem::path bundle_dir;
    if (effective.out_dir.empty()) {
      bundle_dir = aw::util::GetAppDataDir() / "support_bundles" / NowIsoUtcForPath();
    } else {
      bundle_dir = effective.out_dir;
    }

    aw::util::EnsureDir(bundle_dir);

    const auto staging_dir = bundle_dir / "staging";
    std::error_code rm_ec;
    std::filesystem::remove_all(staging_dir, rm_ec);
    aw::util::EnsureDir(staging_dir);

    const auto appdata = aw::util::GetAppDataDir();
    const auto logs_dir = appdata / "logs";
    const auto actions_path = logs_dir / "actions.jsonl";
    const auto app_log_path = logs_dir / "Integritellent.log";
    const auto db_path = aw::store::GetDefaultWorkspaceDbPath();
    const auto snapshots_dir = appdata / "workspace" / "snapshots";

    int schema_version = 0;
    nlohmann::json db_summary;
    {
      std::error_code ec;
      if (!std::filesystem::exists(db_path, ec)) {
        db_summary["error"] = "workspace db not found";
      } else {
        ScopedSqlite db;
        std::string db_err;
        if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, &db_err)) {
          db_summary["error"] = db_err.empty() ? "failed to open db" : db_err;
        } else {
          int64_t schema_version64 = 0;
          if (QueryInt64(db.db, "SELECT MAX(version) FROM schema_version",
                         &schema_version64, &db_err)) {
            schema_version = static_cast<int>(schema_version64);
          } else {
            db_summary["error"] = db_err;
          }

          nlohmann::json migrations;
          if (!QuerySchemaVersions(db.db, &migrations, &db_err)) {
            db_summary["migrations_error"] = db_err;
          } else {
            db_summary["migrations_applied"] = migrations;
          }

          std::map<std::string, int64_t> counts;
          if (!QueryBlockCounts(db.db, &counts, &db_err)) {
            db_summary["blocks_error"] = db_err;
          } else {
            nlohmann::json by_type = nlohmann::json::object();
            for (const auto& [key, value] : counts) {
              by_type[key] = value;
            }
            db_summary["blocks_by_type"] = by_type;
            auto get_count = [&](const std::string& key) -> int64_t {
              const auto it = counts.find(key);
              return it == counts.end() ? 0 : it->second;
            };
            db_summary["runs"] = get_count("run");
            db_summary["rebuilds"] = get_count("rebuild");
            db_summary["snapshots"] = get_count("snapshot");
            db_summary["pages"] = get_count("page");
          }

          int64_t schema_count = 0;
          if (QueryInt64(db.db, "SELECT COUNT(*) FROM schemas", &schema_count, &db_err)) {
            db_summary["schemas"] = schema_count;
          } else {
            db_summary["schemas_error"] = db_err;
          }

          int64_t view_count = 0;
          if (QueryInt64(db.db, "SELECT COUNT(*) FROM views", &view_count, &db_err)) {
            db_summary["views"] = view_count;
          } else {
            db_summary["views_error"] = db_err;
          }
        }
      }
      db_summary["schema_version"] = schema_version;
      if (!WriteJsonFile(staging_dir / "db_summary.json", db_summary,
                         effective.redact_urls, &result.error)) {
        return result;
      }
    }

    nlohmann::json manifest;
    manifest["app_version"] = aw::util::GetAppVersion();
    manifest["commit"] = aw::util::GetGitCommitShort();
    manifest["build_ts_utc"] = aw::util::GetBuildTimestampUtc();
    manifest["build_config"] = aw::util::GetBuildConfig();
    manifest["reference_shell_version"] = aw::util::GetCefVersion();
    manifest["db_schema_version"] = schema_version;
    manifest["export_ts_utc"] = NowIsoUtc();
    manifest["params"] = nlohmann::json{
        {"include_db", effective.include_db},
        {"include_actions_tail", effective.include_actions_tail},
        {"include_full_actions", effective.include_full_actions},
        {"include_snapshots", effective.include_snapshots},
        {"redact_urls", effective.redact_urls},
        {"actions_tail_lines", effective.actions_tail_lines},
    };
    if (!WriteJsonFile(staging_dir / "support_manifest.json", manifest,
                       effective.redact_urls, &result.error)) {
      return result;
    }

    if (effective.include_actions_tail) {
      std::error_code ec;
      if (std::filesystem::exists(actions_path, ec)) {
        if (!WriteActionsTail(actions_path, staging_dir / "actions_tail.jsonl",
                              effective.actions_tail_lines, effective.redact_urls,
                              &result.error)) {
          return result;
        }
      }
    }

    if (effective.include_full_actions) {
      std::error_code ec;
      if (std::filesystem::exists(actions_path, ec)) {
        if (!WriteActionsFull(actions_path, staging_dir / "actions_full.jsonl",
                              effective.redact_urls, &result.error)) {
          return result;
        }
      }
    }

    {
      std::error_code ec;
      if (std::filesystem::exists(app_log_path, ec)) {
        std::string log_err;
        CopyTextFileWithRedaction(app_log_path, staging_dir / "app_native.log",
                                  effective.redact_urls, &log_err);
      }
    }

    const auto latest_selfcheck =
        FindLatestFile(appdata / "runs", "snapshot_selfcheck.txt");
    if (latest_selfcheck) {
      std::string payload;
      const auto bytes = aw::util::ReadFileBytes(*latest_selfcheck);
      if (bytes) {
        payload.assign(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        if (effective.redact_urls) {
          payload = RedactUrlsInText(payload);
        }
        if (!WriteTextFile(staging_dir / "snapshot_selfcheck.txt", payload, &result.error)) {
          return result;
        }
      }
    }

    if (effective.include_snapshots) {
      if (!CopyDirectoryRecursive(snapshots_dir, staging_dir / "snapshots", &result.error)) {
        return result;
      }
    }

    if (effective.include_db) {
      std::error_code ec;
      if (std::filesystem::exists(db_path, ec)) {
        ScopedSqlite src;
        ScopedSqlite dst;
        std::string db_err;
        const auto export_db = staging_dir / "integritellent.db";
        if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &src.db, &db_err)) {
          result.error = db_err.empty() ? "failed to open db for export" : db_err;
          return result;
        }
        if (!OpenSqlite(export_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                        &dst.db, &db_err)) {
          result.error = db_err.empty() ? "failed to create db export" : db_err;
          return result;
        }
        if (!SqliteBackup(src.db, dst.db, &db_err)) {
          result.error = db_err.empty() ? "db export failed" : db_err;
          return result;
        }
        const std::string warning =
            "WARNING: integritellent.db may contain user notes or page content.\n";
        if (!WriteTextFile(staging_dir / "WARNING.txt", warning, &result.error)) {
          return result;
        }
      }
    }

    const auto zip_path = bundle_dir / "integritellent-support.zip";
    const auto zip_temp = bundle_dir / "integritellent-support.tmp.zip";
    std::filesystem::remove(zip_temp, rm_ec);
    if (!aw::util::CreateZipArchiveFromDirectory(staging_dir, zip_temp, &result.error)) {
      return result;
    }
    std::error_code mv_ec;
    std::filesystem::rename(zip_temp, zip_path, mv_ec);
    if (mv_ec) {
      std::filesystem::copy_file(zip_temp, zip_path,
                                 std::filesystem::copy_options::overwrite_existing, mv_ec);
      std::filesystem::remove(zip_temp, rm_ec);
    }
    std::filesystem::remove_all(staging_dir, rm_ec);

    result.ok = true;
    result.bundle_path = zip_path;
    result.bundle_dir = bundle_dir;
    return result;
  } catch (const std::exception& e) {
    result.error = e.what();
    return result;
  }
}

}  // namespace aw::integrations
