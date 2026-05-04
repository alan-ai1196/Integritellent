#include "runner-common/share_selfcheck_support.h"

#include <cctype>
#include <fstream>
#include <string>
#include <unordered_set>

#include "runner-common/runner_support.h"
#include "contracts/template_release_manifest.h"
#include "util/archive_zip.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw::runner::shared
{
  namespace
  {
    bool ShareIsUrlTerminator(char c)
    {
      if (std::isspace(static_cast<unsigned char>(c)))
      {
        return true;
      }
      switch (c)
      {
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

    size_t ShareFindNextUrlStart(const std::string &input, size_t from)
    {
      const auto http = input.find("http://", from);
      const auto https = input.find("https://", from);
      if (http == std::string::npos)
      {
        return https;
      }
      if (https == std::string::npos)
      {
        return http;
      }
      return std::min(http, https);
    }

    bool ShareScanJsonForUrlViolation(const nlohmann::json &value, std::string *out_url)
    {
      if (value.is_string())
      {
        return ShareFindUrlWithQueryHash(value.get<std::string>(), out_url);
      }
      if (value.is_array())
      {
        for (const auto &item : value)
        {
          if (ShareScanJsonForUrlViolation(item, out_url))
          {
            return true;
          }
        }
      }
      else if (value.is_object())
      {
        for (const auto &item : value.items())
        {
          if (ShareScanJsonForUrlViolation(item.value(), out_url))
          {
            return true;
          }
        }
      }
      return false;
    }
  } // namespace

  bool ShareFindUrlWithQueryHash(const std::string &input, std::string *out_url)
  {
    size_t pos = 0;
    while (pos < input.size())
    {
      const auto start = ShareFindNextUrlStart(input, pos);
      if (start == std::string::npos)
      {
        break;
      }
      size_t end = start;
      while (end < input.size() && !ShareIsUrlTerminator(input[end]))
      {
        end++;
      }
      const std::string url = input.substr(start, end - start);
      if (url.find('?') != std::string::npos || url.find('#') != std::string::npos)
      {
        if (out_url)
        {
          *out_url = url;
        }
        return true;
      }
      pos = end;
    }
    return false;
  }

  bool ShareScanJsonTextForUrlViolation(const std::string &text,
                                        std::string *out_url,
                                        std::string *error)
  {
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(text);
      return ShareScanJsonForUrlViolation(parsed, out_url);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
  }

  bool ShareReadFileToString(const std::filesystem::path &path,
                             std::string *out,
                             std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "output is null";
      }
      return false;
    }
    const auto bytes = aw::util::ReadFileBytes(path);
    if (!bytes)
    {
      if (error)
      {
        *error = "failed to read file: " + path.string();
      }
      return false;
    }
    out->assign(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    return true;
  }

  bool ShareWriteTextFile(const std::filesystem::path &path,
                          const std::string &data,
                          std::string *error)
  {
    std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
      {
        *error = "failed to write: " + path.string();
      }
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out)
    {
      if (error)
      {
        *error = "failed to write: " + path.string();
      }
      return false;
    }
    return true;
  }

  bool ShareZipContainsEntry(const std::filesystem::path &zip_path,
                             const std::string &entry_name,
                             std::string *error)
  {
    bool contains = false;
    if (!aw::util::ZipArchiveContainsEntry(zip_path, entry_name, &contains, error))
    {
      return false;
    }
    if (!contains)
    {
      if (error)
      {
        *error = "zip missing entry: " + entry_name;
      }
      return false;
    }
    return true;
  }

  bool ShareZipHasPrefix(const std::filesystem::path &zip_path,
                         const std::string &prefix,
                         bool *has_prefix,
                         std::string *error)
  {
    return aw::util::ZipArchiveHasPrefix(zip_path, prefix, has_prefix, error);
  }

  bool ShareValidateManifest(const nlohmann::json &manifest,
                             const ShareManifestIncludes &expected,
                             std::string *error)
  {
    if (!manifest.is_object())
    {
      if (error)
      {
        *error = "manifest is not an object";
      }
      return false;
    }
    if (manifest.value("template_version", "") != "0.2")
    {
      if (error)
      {
        *error = "manifest template_version mismatch";
      }
      return false;
    }
    if (!manifest.contains("included") || !manifest.at("included").is_object())
    {
      if (error)
      {
        *error = "manifest missing included";
      }
      return false;
    }
    const auto &included = manifest.at("included");
    auto require_bool = [&](const char *key, bool expected_value) -> bool
    {
      if (!included.contains(key) || !included.at(key).is_boolean())
      {
        if (error)
        {
          *error = std::string("manifest missing included.") + key;
        }
        return false;
      }
      if (included.at(key).get<bool>() != expected_value)
      {
        if (error)
        {
          *error = std::string("manifest included.") + key + " mismatch";
        }
        return false;
      }
      return true;
    };
    if (!require_bool("urls", expected.urls) || !require_bool("scroll", expected.scroll) ||
        !require_bool("screenshot", expected.screenshot) ||
        !require_bool("mhtml", expected.mhtml))
    {
      return false;
    }
    if (!manifest.contains("safety") || !manifest.at("safety").is_object())
    {
      if (error)
      {
        *error = "manifest missing safety";
      }
      return false;
    }
    const auto &safety = manifest.at("safety");
    if (safety.value("url_sanitized", false) != expected.urls ||
        safety.value("query_hash_removed", false) != expected.urls)
    {
      if (error)
      {
        *error = "manifest safety flags invalid";
      }
      return false;
    }
    return true;
  }

  bool ShareValidateTemplateProjectionManifest(const nlohmann::json &manifest,
                                               const ShareTemplateProjectionExpectations &expected,
                                               std::string *error)
  {
    aw::engine::contracts::TemplateReleaseManifest parsed;
    if (!aw::engine::contracts::ParseTemplateReleaseManifest(manifest, &parsed, error))
    {
      return false;
    }

    if (parsed.template_kind != expected.template_kind)
    {
      if (error)
      {
        *error = "manifest template_kind mismatch";
      }
      return false;
    }

    if (std::string(aw::engine::contracts::TemplatePromotionStateToString(parsed.template_promotion_state)) !=
        expected.template_promotion_state)
    {
      if (error)
      {
        *error = "manifest template_promotion_state mismatch";
      }
      return false;
    }

    if (expected.require_source_workspace_ref &&
        (!parsed.source_workspace_ref || parsed.source_workspace_ref->empty()))
    {
      if (error)
      {
        *error = "manifest source_workspace_ref missing";
      }
      return false;
    }

    if (expected.require_narrative_refs)
    {
      if (parsed.narrative_refs.empty())
      {
        if (error)
        {
          *error = "manifest narrative_refs missing";
        }
        return false;
      }
      if (parsed.readme_ref.value_or("") != "README_share.md")
      {
        if (error)
        {
          *error = "manifest readme_ref mismatch";
        }
        return false;
      }
      if (parsed.share_card_ref.value_or("") != "share_card.txt")
      {
        if (error)
        {
          *error = "manifest share_card_ref mismatch";
        }
        return false;
      }
    }

    return true;
  }

  bool ShareValidateTemplateManifestFile(const std::filesystem::path &manifest_path,
                                         std::string *error)
  {
    std::string text;
    if (!ShareReadFileToString(manifest_path, &text, error))
    {
      return false;
    }

    nlohmann::json manifest;
    try
    {
      manifest = aw::util::ParseJsonStrict(text);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }

    ShareTemplateProjectionExpectations expected;
    return ShareValidateTemplateProjectionManifest(manifest, expected, error);
  }

  bool ShareValidateTemplateTables(const std::filesystem::path &db_path,
                                   std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    const std::unordered_set<std::string> allowed = {
        "schema_version", "blocks", "properties", "relations", "schemas", "views"};
    const char *sql = "SELECT name FROM sqlite_master WHERE type='table'";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
      if (error)
      {
        *error = sqlite3_errmsg(db.db);
      }
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
      const char *name = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
      if (!name)
      {
        continue;
      }
      const std::string table = name;
      if (table.rfind("sqlite_", 0) == 0)
      {
        continue;
      }
      if (allowed.find(table) == allowed.end())
      {
        sqlite3_finalize(stmt);
        if (error)
        {
          *error = "template db has unexpected table: " + table;
        }
        return false;
      }
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool ShareValidateTemplateBlockTypes(const std::filesystem::path &db_path,
                                       std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    const std::unordered_set<std::string> allowed = {"page", "paragraph", "code"};
    const char *sql = "SELECT DISTINCT type FROM blocks";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
      if (error)
      {
        *error = sqlite3_errmsg(db.db);
      }
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
      const char *type = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
      if (!type)
      {
        continue;
      }
      const std::string value = type;
      if (allowed.find(value) == allowed.end())
      {
        sqlite3_finalize(stmt);
        if (error)
        {
          *error = "template db has unexpected block type: " + value;
        }
        return false;
      }
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool ShareScanDbForUrlViolations(const std::filesystem::path &db_path,
                                   std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    struct ColumnScan
    {
      const char *sql;
      const char *label;
    };
    const ColumnScan scans[] = {
        {"SELECT value_json FROM properties", "properties.value_json"},
        {"SELECT schema_json FROM schemas", "schemas.schema_json"},
        {"SELECT view_json FROM views", "views.view_json"},
    };
    for (const auto &scan : scans)
    {
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(db.db, scan.sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
        {
          *error = sqlite3_errmsg(db.db);
        }
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *text = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        if (!text)
        {
          continue;
        }
        std::string url;
        std::string parse_err;
        const bool found = ShareScanJsonTextForUrlViolation(text, &url, &parse_err);
        if (!parse_err.empty())
        {
          sqlite3_finalize(stmt);
          if (error)
          {
            *error = "failed to parse JSON in " + std::string(scan.label);
          }
          return false;
        }
        if (found)
        {
          sqlite3_finalize(stmt);
          if (error)
          {
            *error = "url contains query/hash in " + std::string(scan.label) + ": " + url;
          }
          return false;
        }
      }
      sqlite3_finalize(stmt);
    }
    return true;
  }

} // namespace aw::runner::shared
