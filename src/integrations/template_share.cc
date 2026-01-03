#include "integrations/template_share.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "include/cef_file_util.h"
#include "include/cef_stream.h"
#include "include/cef_zip_reader.h"
#include "nlohmann/json.hpp"
#include "sqlite3.h"
#include "store/store_db.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw::integrations
{
  namespace
  {

    using namespace std::chrono;

    struct ScopedSqlite
    {
      sqlite3 *db = nullptr;
      ~ScopedSqlite()
      {
        if (db)
          sqlite3_close(db);
      }
    };

    struct SafetyScan
    {
      std::set<std::string> sensitive_domains;
      std::set<std::string> token_keywords;
    };

    int64_t NowUnixMs()
    {
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string NowIsoUtcForPath()
    {
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);
      std::tm tm{};
      gmtime_s(&tm, &now_t);
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);
      return std::string(buf) + "Z";
    }

    bool OpenSqlite(const std::filesystem::path &path, int flags, sqlite3 **out,
                    std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "sqlite output is null";
        return false;
      }
      *out = nullptr;
      const int rc = sqlite3_open_v2(path.string().c_str(), out, flags, nullptr);
      if (rc != SQLITE_OK)
      {
        if (error)
        {
          *error = *out ? sqlite3_errmsg(*out) : sqlite3_errstr(rc);
        }
        if (*out)
        {
          sqlite3_close(*out);
          *out = nullptr;
        }
        return false;
      }
      sqlite3_busy_timeout(*out, 2000);
      return true;
    }

    bool ExecSql(sqlite3 *db, const std::string &sql, std::string *error)
    {
      char *err_msg = nullptr;
      const int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &err_msg);
      if (rc != SQLITE_OK)
      {
        if (error)
        {
          if (err_msg)
          {
            *error = err_msg;
          }
          else if (db)
          {
            *error = sqlite3_errmsg(db);
          }
          else
          {
            *error = "sqlite exec failed";
          }
        }
        sqlite3_free(err_msg);
        return false;
      }
      return true;
    }

    bool WriteTextFile(const std::filesystem::path &path, const std::string &data,
                       std::string *error)
    {
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to write: " + path.string();
        return false;
      }
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      if (!out)
      {
        if (error)
          *error = "failed to write: " + path.string();
        return false;
      }
      return true;
    }

    bool IsUrlTerminator(char c)
    {
      if (std::isspace(static_cast<unsigned char>(c)))
        return true;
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

    size_t FindNextUrlStart(const std::string &input, size_t from)
    {
      const auto http = input.find("http://", from);
      const auto https = input.find("https://", from);
      if (http == std::string::npos)
        return https;
      if (https == std::string::npos)
        return http;
      return std::min(http, https);
    }

    std::string SanitizeUrl(std::string url)
    {
      const auto q = url.find('?');
      const auto h = url.find('#');
      size_t cut = std::string::npos;
      if (q != std::string::npos)
        cut = q;
      if (h != std::string::npos)
        cut = std::min(cut, h);
      if (cut != std::string::npos)
      {
        url.resize(cut);
      }
      return url;
    }

    std::string ExtractDomain(const std::string &url)
    {
      size_t start = url.find("://");
      start = (start == std::string::npos) ? 0 : start + 3;
      size_t end = url.find_first_of("/?#", start);
      std::string host = url.substr(start, end == std::string::npos ? url.size() - start
                                                                    : end - start);
      const auto at = host.rfind('@');
      if (at != std::string::npos)
      {
        host = host.substr(at + 1);
      }
      const auto colon = host.find(':');
      if (colon != std::string::npos)
      {
        host = host.substr(0, colon);
      }
      host = aw::util::ToLowerAscii(host);
      while (!host.empty() && host.back() == '.')
      {
        host.pop_back();
      }
      return host;
    }

    bool IsSensitiveDomain(const std::string &domain)
    {
      if (domain.empty())
        return false;
      static const std::vector<std::string> kSensitiveHints = {
          "paypal.com", "stripe.com", "squareup.com", "checkout.",
          "bank", "chase.com", "wellsfargo.com", "capitalone.com", "citi.com",
          "oauth", "auth", "login", "sso", "okta.com", "auth0.com",
          "workday.com", "bamboohr.com", "salesforce.com", "hubspot.com",
          "zendesk.com"};
      for (const auto &hint : kSensitiveHints)
      {
        if (domain.find(hint) != std::string::npos)
        {
          return true;
        }
      }
      return false;
    }

    void ScanTokenKeywords(const std::string &text, SafetyScan *scan)
    {
      if (!scan)
        return;
      static const std::vector<std::string> kTokens = {
          "authorization", "bearer", "token", "cookie", "set-cookie",
          "session", "apikey", "secret"};
      const auto lower = aw::util::ToLowerAscii(text);
      for (const auto &token : kTokens)
      {
        if (lower.find(token) != std::string::npos)
        {
          scan->token_keywords.insert(token);
        }
      }
    }

    std::string RedactAndScanText(const std::string &input, SafetyScan *scan)
    {
      ScanTokenKeywords(input, scan);
      std::string out;
      size_t pos = 0;
      while (pos < input.size())
      {
        const auto start = FindNextUrlStart(input, pos);
        if (start == std::string::npos)
        {
          out.append(input.substr(pos));
          break;
        }
        out.append(input.substr(pos, start - pos));
        size_t end = start;
        while (end < input.size() && !IsUrlTerminator(input[end]))
        {
          end++;
        }
        const std::string url = input.substr(start, end - start);
        const std::string sanitized = SanitizeUrl(url);
        const std::string domain = ExtractDomain(url);
        if (scan && IsSensitiveDomain(domain))
        {
          scan->sensitive_domains.insert(domain);
        }
        out.append(sanitized);
        pos = end;
      }
      return out;
    }

    void RedactAndScanJson(nlohmann::json *value, SafetyScan *scan)
    {
      if (!value)
        return;
      if (value->is_string())
      {
        *value = RedactAndScanText(value->get<std::string>(), scan);
        return;
      }
      if (value->is_array())
      {
        for (auto &item : *value)
        {
          RedactAndScanJson(&item, scan);
        }
        return;
      }
      if (value->is_object())
      {
        for (auto &item : value->items())
        {
          RedactAndScanJson(&item.value(), scan);
        }
      }
    }

    std::string SanitizeFileName(const std::string &input)
    {
      std::string out;
      out.reserve(input.size());
      for (unsigned char c : input)
      {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
        {
          out.push_back(static_cast<char>(c));
        }
        else if (c == ' ' || c == '\t')
        {
          out.push_back('_');
        }
      }
      if (out.empty())
      {
        return "template";
      }
      return out;
    }

    bool IsSafeZipEntry(const std::filesystem::path &rel_path)
    {
      if (rel_path.is_absolute())
        return false;
      for (const auto &part : rel_path)
      {
        if (part == "..")
        {
          return false;
        }
      }
      return true;
    }

    bool ExtractZip(const std::filesystem::path &zip_path,
                    const std::filesystem::path &out_dir,
                    std::string *error)
    {
      CefRefPtr<CefStreamReader> stream =
          CefStreamReader::CreateForFile(zip_path.wstring());
      if (!stream)
      {
        if (error)
          *error = "failed to open zip stream";
        return false;
      }
      CefRefPtr<CefZipReader> reader = CefZipReader::Create(stream);
      if (!reader)
      {
        if (error)
          *error = "failed to open zip";
        return false;
      }
      bool has_file = reader->MoveToFirstFile();
      if (!has_file)
      {
        return true;
      }
      do
      {
        const std::string name = reader->GetFileName();
        if (name.empty())
        {
          continue;
        }
        std::filesystem::path rel = std::filesystem::path(name);
        if (!IsSafeZipEntry(rel))
        {
          if (error)
            *error = "zip entry path is unsafe";
          return false;
        }
        const bool is_dir =
            (!name.empty() && (name.back() == '/' || name.back() == '\\'));
        const auto target = out_dir / rel;
        if (is_dir)
        {
          try
          {
            aw::util::EnsureDir(target);
          }
          catch (const std::exception &e)
          {
            if (error)
              *error = e.what();
            return false;
          }
          continue;
        }
        try
        {
          aw::util::EnsureDir(target.parent_path());
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        if (!reader->OpenFile(CefString()))
        {
          if (error)
            *error = "zip entry open failed";
          return false;
        }
        std::ofstream out(target, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
          reader->CloseFile();
          if (error)
            *error = "failed to write: " + target.string();
          return false;
        }
        char buffer[8192];
        int bytes = 0;
        while ((bytes = reader->ReadFile(buffer, sizeof(buffer))) > 0)
        {
          out.write(buffer, bytes);
        }
        reader->CloseFile();
      } while (reader->MoveToNextFile());
      return true;
    }

    bool CopySqlSchema(sqlite3 *src_db, sqlite3 *dst_db,
                       const std::vector<std::string> &tables,
                       std::string *error)
    {
      const char *table_sql =
          "SELECT sql FROM sqlite_master WHERE type='table' AND name=? AND sql IS NOT NULL";
      const char *index_sql =
          "SELECT sql FROM sqlite_master WHERE type='index' AND tbl_name=? AND sql IS NOT NULL";
      sqlite3_stmt *table_stmt = nullptr;
      sqlite3_stmt *index_stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, table_sql, -1, &table_stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }
      if (sqlite3_prepare_v2(src_db, index_sql, -1, &index_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(table_stmt);
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }

      for (const auto &table : tables)
      {
        sqlite3_reset(table_stmt);
        sqlite3_bind_text(table_stmt, 1, table.c_str(), -1, SQLITE_TRANSIENT);
        const int step = sqlite3_step(table_stmt);
        if (step != SQLITE_ROW)
        {
          sqlite3_finalize(table_stmt);
          sqlite3_finalize(index_stmt);
          if (error)
            *error = "missing schema for table: " + table;
          return false;
        }
        const char *sql = reinterpret_cast<const char *>(sqlite3_column_text(table_stmt, 0));
        if (!sql || !ExecSql(dst_db, sql, error))
        {
          sqlite3_finalize(table_stmt);
          sqlite3_finalize(index_stmt);
          if (error && error->empty())
            *error = "failed to create table: " + table;
          return false;
        }

        sqlite3_reset(index_stmt);
        sqlite3_bind_text(index_stmt, 1, table.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(index_stmt) == SQLITE_ROW)
        {
          const char *idx_sql =
              reinterpret_cast<const char *>(sqlite3_column_text(index_stmt, 0));
          if (!idx_sql)
            continue;
          if (!ExecSql(dst_db, idx_sql, error))
          {
            sqlite3_finalize(table_stmt);
            sqlite3_finalize(index_stmt);
            return false;
          }
        }
      }
      sqlite3_finalize(table_stmt);
      sqlite3_finalize(index_stmt);
      return true;
    }

    bool BlocksHasPosition(sqlite3 *db, std::string *error)
    {
      const char *sql = "PRAGMA table_info(blocks)";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return false;
      }
      bool has_position = false;
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *name = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        if (name && std::string(name) == "position")
        {
          has_position = true;
          break;
        }
      }
      sqlite3_finalize(stmt);
      return has_position;
    }

    std::optional<std::string> FindEntryPageId(sqlite3 *db, std::string *error)
    {
      sqlite3_stmt *stmt = nullptr;
      const char *sql_home =
          "SELECT id FROM blocks WHERE type='page' AND id='page_home' LIMIT 1";
      if (sqlite3_prepare_v2(db, sql_home, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return std::nullopt;
      }
      if (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const std::string entry = id ? id : "";
        sqlite3_finalize(stmt);
        if (!entry.empty())
          return entry;
      }
      sqlite3_finalize(stmt);

      const char *sql_any =
          "SELECT id FROM blocks WHERE type='page' ORDER BY updated_at DESC LIMIT 1";
      if (sqlite3_prepare_v2(db, sql_any, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(db);
        return std::nullopt;
      }
      if (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const std::string entry = id ? id : "";
        sqlite3_finalize(stmt);
        if (!entry.empty())
          return entry;
      }
      sqlite3_finalize(stmt);
      if (error)
        *error = "no page blocks found";
      return std::nullopt;
    }

    bool CopySchemas(sqlite3 *src_db, sqlite3 *dst_db, SafetyScan *scan,
                     std::string *error)
    {
      const char *sql = "SELECT schema_id, name, schema_json FROM schemas";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }
      const char *insert_sql =
          "INSERT INTO schemas (schema_id, name, schema_json) VALUES (?, ?, ?)";
      sqlite3_stmt *insert_stmt = nullptr;
      if (sqlite3_prepare_v2(dst_db, insert_sql, -1, &insert_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = sqlite3_errmsg(dst_db);
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *schema_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *name = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        const char *schema_json = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
        std::string cleaned = schema_json ? schema_json : "";
        if (!cleaned.empty())
        {
          try
          {
            auto parsed = aw::util::ParseJsonStrict(cleaned);
            RedactAndScanJson(&parsed, scan);
            cleaned = aw::util::DumpCanonical(parsed);
          }
          catch (...)
          {
          }
        }
        sqlite3_reset(insert_stmt);
        sqlite3_bind_text(insert_stmt, 1, schema_id ? schema_id : "", -1, SQLITE_TRANSIENT);
        if (name)
        {
          sqlite3_bind_text(insert_stmt, 2, name, -1, SQLITE_TRANSIENT);
        }
        else
        {
          sqlite3_bind_null(insert_stmt, 2);
        }
        sqlite3_bind_text(insert_stmt, 3, cleaned.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(insert_stmt) != SQLITE_DONE)
        {
          sqlite3_finalize(stmt);
          sqlite3_finalize(insert_stmt);
          if (error)
            *error = sqlite3_errmsg(dst_db);
          return false;
        }
      }
      sqlite3_finalize(stmt);
      sqlite3_finalize(insert_stmt);
      return true;
    }

    bool CopyViews(sqlite3 *src_db, sqlite3 *dst_db, SafetyScan *scan,
                   std::string *error)
    {
      const char *sql = "SELECT view_id, schema_id, name, view_type, view_json FROM views";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }
      const char *insert_sql =
          "INSERT INTO views (view_id, schema_id, name, view_type, view_json) "
          "VALUES (?, ?, ?, ?, ?)";
      sqlite3_stmt *insert_stmt = nullptr;
      if (sqlite3_prepare_v2(dst_db, insert_sql, -1, &insert_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = sqlite3_errmsg(dst_db);
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *view_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *schema_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        const char *name = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
        const char *view_type = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 3));
        const char *view_json = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 4));
        std::string cleaned = view_json ? view_json : "";
        if (!cleaned.empty())
        {
          try
          {
            auto parsed = aw::util::ParseJsonStrict(cleaned);
            RedactAndScanJson(&parsed, scan);
            cleaned = aw::util::DumpCanonical(parsed);
          }
          catch (...)
          {
          }
        }
        sqlite3_reset(insert_stmt);
        sqlite3_bind_text(insert_stmt, 1, view_id ? view_id : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 2, schema_id ? schema_id : "", -1, SQLITE_TRANSIENT);
        if (name)
        {
          sqlite3_bind_text(insert_stmt, 3, name, -1, SQLITE_TRANSIENT);
        }
        else
        {
          sqlite3_bind_null(insert_stmt, 3);
        }
        sqlite3_bind_text(insert_stmt, 4, view_type ? view_type : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 5, cleaned.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(insert_stmt) != SQLITE_DONE)
        {
          sqlite3_finalize(stmt);
          sqlite3_finalize(insert_stmt);
          if (error)
            *error = sqlite3_errmsg(dst_db);
          return false;
        }
      }
      sqlite3_finalize(stmt);
      sqlite3_finalize(insert_stmt);
      return true;
    }

    bool CopyBlocks(sqlite3 *src_db, sqlite3 *dst_db,
                    std::unordered_set<std::string> *out_ids,
                    std::string *error)
    {
      if (!out_ids)
      {
        if (error)
          *error = "block id output is null";
        return false;
      }
      out_ids->clear();
      const bool has_position = BlocksHasPosition(src_db, error);
      if (error && !error->empty())
      {
        return false;
      }

      const char *sql_with_pos =
          "SELECT id, type, parent_id, created_at, updated_at, position "
          "FROM blocks WHERE type IN ('page', 'paragraph', 'code')";
      const char *sql_no_pos =
          "SELECT id, type, parent_id, created_at, updated_at "
          "FROM blocks WHERE type IN ('page', 'paragraph', 'code')";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, has_position ? sql_with_pos : sql_no_pos, -1, &stmt,
                             nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }

      const char *insert_with_pos =
          "INSERT INTO blocks (id, type, parent_id, created_at, updated_at, position) "
          "VALUES (?, ?, ?, ?, ?, ?)";
      const char *insert_no_pos =
          "INSERT INTO blocks (id, type, parent_id, created_at, updated_at) "
          "VALUES (?, ?, ?, ?, ?)";
      sqlite3_stmt *insert_stmt = nullptr;
      if (sqlite3_prepare_v2(dst_db, has_position ? insert_with_pos : insert_no_pos, -1,
                             &insert_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = sqlite3_errmsg(dst_db);
        return false;
      }

      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *type = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        const char *parent_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
        const int64_t created_at = sqlite3_column_int64(stmt, 3);
        const int64_t updated_at = sqlite3_column_int64(stmt, 4);
        const int64_t position = has_position ? sqlite3_column_int64(stmt, 5) : 0;
        const std::string id_str = id ? id : "";
        out_ids->insert(id_str);

        sqlite3_reset(insert_stmt);
        sqlite3_bind_text(insert_stmt, 1, id ? id : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 2, type ? type : "", -1, SQLITE_TRANSIENT);
        if (parent_id)
        {
          sqlite3_bind_text(insert_stmt, 3, parent_id, -1, SQLITE_TRANSIENT);
        }
        else
        {
          sqlite3_bind_null(insert_stmt, 3);
        }
        sqlite3_bind_int64(insert_stmt, 4, created_at);
        sqlite3_bind_int64(insert_stmt, 5, updated_at);
        if (has_position)
        {
          sqlite3_bind_int64(insert_stmt, 6, position);
        }
        if (sqlite3_step(insert_stmt) != SQLITE_DONE)
        {
          sqlite3_finalize(stmt);
          sqlite3_finalize(insert_stmt);
          if (error)
            *error = sqlite3_errmsg(dst_db);
          return false;
        }
      }
      sqlite3_finalize(stmt);
      sqlite3_finalize(insert_stmt);
      return true;
    }

    bool CopyProperties(sqlite3 *src_db, sqlite3 *dst_db,
                        const std::unordered_set<std::string> &ids,
                        SafetyScan *scan, std::string *error)
    {
      const char *sql = "SELECT block_id, key, value_type, value_json FROM properties";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }
      const char *insert_sql =
          "INSERT INTO properties (block_id, key, value_type, value_json) "
          "VALUES (?, ?, ?, ?)";
      sqlite3_stmt *insert_stmt = nullptr;
      if (sqlite3_prepare_v2(dst_db, insert_sql, -1, &insert_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = sqlite3_errmsg(dst_db);
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *block_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *key = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        const char *value_type =
            reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
        const char *value_json =
            reinterpret_cast<const char *>(sqlite3_column_text(stmt, 3));
        if (!block_id || ids.find(block_id) == ids.end())
        {
          continue;
        }
        std::string cleaned = value_json ? value_json : "";
        if (!cleaned.empty())
        {
          try
          {
            auto parsed = aw::util::ParseJsonStrict(cleaned);
            RedactAndScanJson(&parsed, scan);
            cleaned = aw::util::DumpCanonical(parsed);
          }
          catch (...)
          {
          }
        }
        sqlite3_reset(insert_stmt);
        sqlite3_bind_text(insert_stmt, 1, block_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 2, key ? key : "", -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 3, value_type ? value_type : "", -1,
                          SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 4, cleaned.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(insert_stmt) != SQLITE_DONE)
        {
          sqlite3_finalize(stmt);
          sqlite3_finalize(insert_stmt);
          if (error)
            *error = sqlite3_errmsg(dst_db);
          return false;
        }
      }
      sqlite3_finalize(stmt);
      sqlite3_finalize(insert_stmt);
      return true;
    }

    bool CopyRelations(sqlite3 *src_db, sqlite3 *dst_db,
                       const std::unordered_set<std::string> &ids,
                       std::string *error)
    {
      const char *sql = "SELECT from_block_id, to_block_id, rel_type FROM relations";
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(src_db, sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(src_db);
        return false;
      }
      const char *insert_sql =
          "INSERT INTO relations (from_block_id, to_block_id, rel_type) "
          "VALUES (?, ?, ?)";
      sqlite3_stmt *insert_stmt = nullptr;
      if (sqlite3_prepare_v2(dst_db, insert_sql, -1, &insert_stmt, nullptr) != SQLITE_OK)
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = sqlite3_errmsg(dst_db);
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *from_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        const char *to_id = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 1));
        const char *rel_type = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 2));
        if (!from_id || !to_id)
          continue;
        if (ids.find(from_id) == ids.end() || ids.find(to_id) == ids.end())
        {
          continue;
        }
        sqlite3_reset(insert_stmt);
        sqlite3_bind_text(insert_stmt, 1, from_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 2, to_id, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insert_stmt, 3, rel_type ? rel_type : "", -1,
                          SQLITE_TRANSIENT);
        if (sqlite3_step(insert_stmt) != SQLITE_DONE)
        {
          sqlite3_finalize(stmt);
          sqlite3_finalize(insert_stmt);
          if (error)
            *error = sqlite3_errmsg(dst_db);
          return false;
        }
      }
      sqlite3_finalize(stmt);
      sqlite3_finalize(insert_stmt);
      return true;
    }

    bool CopyAdapters(const std::filesystem::path &adapters_dir,
                      const std::filesystem::path &out_dir,
                      SafetyScan *scan,
                      bool *out_included,
                      std::string *error)
    {
      if (out_included)
        *out_included = false;
      if (adapters_dir.empty())
      {
        return true;
      }
      std::error_code ec;
      if (!std::filesystem::exists(adapters_dir, ec))
      {
        return true;
      }
      if (!std::filesystem::is_directory(adapters_dir, ec))
      {
        if (error)
          *error = "adapters dir is not a directory";
        return false;
      }
      const auto target_dir = out_dir / "adapters";
      bool copied_any = false;
      for (const auto &entry : std::filesystem::directory_iterator(adapters_dir, ec))
      {
        if (ec)
        {
          if (error)
            *error = "failed to read adapters dir";
          return false;
        }
        if (!entry.is_regular_file(ec))
        {
          continue;
        }
        if (entry.path().extension() != ".json")
        {
          continue;
        }
        const auto bytes = aw::util::ReadFileBytes(entry.path());
        if (!bytes)
        {
          if (error)
            *error = "failed to read adapter: " + entry.path().string();
          return false;
        }
        std::string payload(reinterpret_cast<const char *>(bytes->data()), bytes->size());
        nlohmann::json parsed;
        try
        {
          parsed = aw::util::ParseJsonStrict(payload);
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        RedactAndScanJson(&parsed, scan);
        std::string cleaned;
        try
        {
          cleaned = aw::util::DumpCanonical(parsed);
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        try
        {
          aw::util::EnsureDir(target_dir);
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        const auto target = target_dir / entry.path().filename();
        if (!WriteTextFile(target, cleaned, error))
        {
          return false;
        }
        copied_any = true;
      }
      if (out_included)
        *out_included = copied_any;
      return true;
    }

    bool CopyTemplateDb(const std::filesystem::path &src_db,
                        const std::filesystem::path &dst_db,
                        std::string *entry_page_id,
                        SafetyScan *scan,
                        std::string *error)
    {
      // Delete existing dst_db if present to ensure clean start
      std::error_code ec;
      if (std::filesystem::exists(dst_db, ec))
      {
        std::filesystem::remove(dst_db, ec);
        if (ec)
        {
          if (error)
            *error = "failed to remove existing dst_db: " + ec.message();
          return false;
        }
      }

      ScopedSqlite src;
      ScopedSqlite dst;
      if (!OpenSqlite(src_db, SQLITE_OPEN_READONLY, &src.db, error))
      {
        return false;
      }
      if (!OpenSqlite(dst_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, &dst.db, error))
      {
        return false;
      }

      // Bootstrap schema_version table before copying other tables, since it's our meta table
      const char *bootstrap_sql = R"sql(
CREATE TABLE IF NOT EXISTS schema_version (
  version INTEGER PRIMARY KEY,
  applied_at INTEGER NOT NULL
);
)sql";
      if (!ExecSql(dst.db, bootstrap_sql, error))
      {
        return false;
      }

      // Copy table schemas (excluding schema_version which we just bootstrapped)
      const std::vector<std::string> tables = {"blocks", "properties",
                                               "relations", "schemas", "views"};
      if (!CopySqlSchema(src.db, dst.db, tables, error))
      {
        return false;
      }

      int schema_version = 0;
      {
        const char *sql = "SELECT MAX(version) FROM schema_version";
        sqlite3_stmt *stmt = nullptr;
        if (sqlite3_prepare_v2(src.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
          if (error)
            *error = sqlite3_errmsg(src.db);
          return false;
        }
        if (sqlite3_step(stmt) == SQLITE_ROW)
        {
          if (sqlite3_column_type(stmt, 0) != SQLITE_NULL)
          {
            schema_version = sqlite3_column_int(stmt, 0);
          }
        }
        sqlite3_finalize(stmt);
      }
      const char *insert_schema =
          "INSERT OR REPLACE INTO schema_version (version, applied_at) VALUES (?, ?)";
      sqlite3_stmt *schema_stmt = nullptr;
      if (sqlite3_prepare_v2(dst.db, insert_schema, -1, &schema_stmt, nullptr) !=
          SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(dst.db);
        return false;
      }
      sqlite3_bind_int(schema_stmt, 1, schema_version);
      sqlite3_bind_int64(schema_stmt, 2, NowUnixMs());
      if (sqlite3_step(schema_stmt) != SQLITE_DONE)
      {
        sqlite3_finalize(schema_stmt);
        if (error)
          *error = sqlite3_errmsg(dst.db);
        return false;
      }
      sqlite3_finalize(schema_stmt);

      if (!CopySchemas(src.db, dst.db, scan, error))
      {
        return false;
      }
      if (!CopyViews(src.db, dst.db, scan, error))
      {
        return false;
      }

      std::unordered_set<std::string> allowed_ids;
      if (!CopyBlocks(src.db, dst.db, &allowed_ids, error))
      {
        return false;
      }
      if (!CopyProperties(src.db, dst.db, allowed_ids, scan, error))
      {
        return false;
      }
      if (!CopyRelations(src.db, dst.db, allowed_ids, error))
      {
        return false;
      }

      if (entry_page_id)
      {
        auto entry = FindEntryPageId(src.db, error);
        if (!entry)
        {
          return false;
        }
        *entry_page_id = *entry;
      }
      return true;
    }

    std::string BuildReadmeText(const TemplateExportParams &params,
                                const std::string &entry_page_id,
                                const std::vector<std::string> &sensitive_domains,
                                const std::vector<std::string> &token_findings,
                                bool adapters_included)
    {
      std::string out;
      out.append("# Integritellent Template (Safe)\n\n");
      out.append("Name: ");
      out.append(params.name.empty() ? "Template" : params.name);
      out.append("\n");
      if (!params.description.empty())
      {
        out.append("Description: ");
        out.append(params.description);
        out.append("\n");
      }
      out.append("Entry page: ");
      out.append(entry_page_id.empty() ? "-" : entry_page_id);
      out.append("\n\n");
      out.append("Included:\n");
      out.append("- Schemas\n");
      out.append("- Views\n");
      out.append("- Pages (page/paragraph/code)\n");
      if (adapters_included)
      {
        out.append("- Adapters (JSON specs only)\n");
      }
      out.append("\nNot included:\n");
      out.append("- Runs / Rebuilds / Log events\n");
      out.append("- Snapshots / Payloads\n");
      out.append("- Session data (cookies/localStorage/tokens)\n\n");
      out.append("Safety:\n");
      out.append("- URLs are sanitized (query strings + hashes removed)\n");
      out.append("- Token keyword scan is best-effort and non-blocking\n\n");
      out.append("Sensitive domain warnings:\n");
      if (sensitive_domains.empty())
      {
        out.append("- None detected\n");
      }
      else
      {
        for (const auto &domain : sensitive_domains)
        {
          out.append("- ");
          out.append(domain);
          out.append("\n");
        }
      }
      out.append("\nToken scan findings:\n");
      if (token_findings.empty())
      {
        out.append("- None detected\n");
      }
      else
      {
        for (const auto &token : token_findings)
        {
          out.append("- ");
          out.append(token);
          out.append("\n");
        }
      }
      out.append("\nImport steps:\n");
      out.append("1. Open Integritellent\n");
      out.append("2. Settings -> Share -> Import Template...\n");
      out.append("3. Select the .integritellent-template.zip\n");
      out.append("4. Open the Start Here page\n");
      return out;
    }

    std::string BuildShareCardText(const TemplateExportParams &params)
    {
      std::string out;
      out.append("Integritellent template: ");
      out.append(params.name.empty() ? "Template" : params.name);
      out.append("\n");
      out.append("Safe-by-default: no runs/snapshots/sessions. URLs sanitized.\n");
      out.append("Import: Settings -> Share -> Import Template...\n");
      return out;
    }

    bool ValidateManifest(const nlohmann::json &manifest, std::string *error)
    {
      if (!manifest.is_object())
      {
        if (error)
          *error = "manifest is not an object";
        return false;
      }
      if (manifest.value("template_version", "") != "0.1")
      {
        if (error)
          *error = "manifest template_version mismatch";
        return false;
      }
      if (!manifest.contains("entry_page_id") || !manifest.at("entry_page_id").is_string())
      {
        if (error)
          *error = "manifest missing entry_page_id";
        return false;
      }
      if (!manifest.contains("included") || !manifest.at("included").is_object())
      {
        if (error)
          *error = "manifest missing included";
        return false;
      }
      const auto &included = manifest.at("included");
      auto require_bool = [&](const char *key, bool expected) -> bool
      {
        if (!included.contains(key) || !included.at(key).is_boolean())
        {
          if (error)
            *error = std::string("manifest missing included.") + key;
          return false;
        }
        if (included.at(key).get<bool>() != expected)
        {
          if (error)
            *error = std::string("manifest included.") + key + " mismatch";
          return false;
        }
        return true;
      };
      if (!require_bool("schemas", true) || !require_bool("views", true) ||
          !require_bool("pages", true) || !require_bool("runs", false) ||
          !require_bool("rebuilds", false) || !require_bool("log_events", false) ||
          !require_bool("snapshots", false) || !require_bool("payloads", false))
      {
        return false;
      }
      if (!manifest.contains("safety") || !manifest.at("safety").is_object())
      {
        if (error)
          *error = "manifest missing safety";
        return false;
      }
      const auto &safety = manifest.at("safety");
      if (!safety.value("url_sanitized", false) || !safety.value("query_hash_removed", false))
      {
        if (error)
          *error = "manifest safety flags invalid";
        return false;
      }
      return true;
    }

  } // namespace

  TemplateExportResult ExportTemplateSafe(const TemplateExportParams &params)
  {
    TemplateExportResult result;
    SafetyScan scan;
    try
    {
      if (params.workspace_dir.empty())
      {
        result.error = "workspace_dir is required";
        return result;
      }
      TemplateExportParams safe_params = params;
      safe_params.name = RedactAndScanText(params.name, &scan);
      safe_params.description = RedactAndScanText(params.description, &scan);
      std::filesystem::path out_dir = params.out_dir;
      if (out_dir.empty())
      {
        out_dir = util::GetAppDataDir() / "share_exports" / NowIsoUtcForPath();
      }
      util::EnsureDir(out_dir);

      const std::string base = SanitizeFileName(
          params.name.empty() ? "template" : params.name);
      const auto zip_path = out_dir / (base + ".integritellent-template.zip");
      const auto readme_path = out_dir / "README_share.md";
      const auto share_card_path = out_dir / "share_card.txt";

      const auto staging_dir = out_dir / "template_staging";
      util::EnsureDir(staging_dir);
      const auto template_db = staging_dir / "template.db";

      std::string entry_page_id;
      if (!CopyTemplateDb(params.workspace_dir / "integritellent.db", template_db,
                          &entry_page_id, &scan, &result.error))
      {
        return result;
      }

      bool adapters_included = false;
      if (!CopyAdapters(params.adapters_dir, staging_dir, &scan, &adapters_included,
                        &result.error))
      {
        return result;
      }

      nlohmann::json manifest;
      manifest["template_version"] = "0.1";
      manifest["created_at_ms"] = NowUnixMs();
      manifest["app_version"] = util::GetAppVersion();
      manifest["commit"] = util::GetGitCommitShort();
      manifest["name"] = safe_params.name;
      manifest["description"] = safe_params.description;
      manifest["entry_page_id"] = entry_page_id;
      manifest["included"] = nlohmann::json{
          {"schemas", true},
          {"views", true},
          {"pages", true},
          {"adapters", adapters_included},
          {"runs", false},
          {"rebuilds", false},
          {"log_events", false},
          {"snapshots", false},
          {"payloads", false},
      };

      std::vector<std::string> sensitive(scan.sensitive_domains.begin(),
                                         scan.sensitive_domains.end());
      std::vector<std::string> tokens(scan.token_keywords.begin(),
                                      scan.token_keywords.end());
      manifest["safety"] = nlohmann::json{
          {"url_sanitized", true},
          {"query_hash_removed", true},
          {"sensitive_domain_warnings", sensitive},
          {"token_scan_findings", tokens},
      };

      const auto manifest_path = staging_dir / "manifest.json";
      std::string manifest_payload;
      try
      {
        manifest_payload = aw::util::DumpCanonical(manifest);
      }
      catch (const std::exception &e)
      {
        result.error = e.what();
        return result;
      }
      if (!WriteTextFile(manifest_path, manifest_payload, &result.error))
      {
        return result;
      }

      const std::string readme = BuildReadmeText(safe_params, entry_page_id, sensitive, tokens,
                                                 adapters_included);
      if (!WriteTextFile(readme_path, readme, &result.error))
      {
        return result;
      }

      const std::string share_card = BuildShareCardText(safe_params);
      if (!WriteTextFile(share_card_path, share_card, &result.error))
      {
        return result;
      }

      if (!CefZipDirectory(staging_dir.wstring(), zip_path.wstring(), false))
      {
        result.error = "failed to zip template";
        return result;
      }

      result.ok = true;
      result.output_dir = out_dir;
      result.zip_path = zip_path;
      result.readme_path = readme_path;
      result.share_card_path = share_card_path;
      result.share_card_text = share_card;
      result.entry_page_id = entry_page_id;
      result.manifest = std::move(manifest);
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
  }

  TemplateImportResult ImportTemplateSafe(const TemplateImportParams &params)
  {
    TemplateImportResult result;
    try
    {
      if (params.zip_path.empty())
      {
        result.error = "zip_path is required";
        return result;
      }
      std::filesystem::path appdata_dir = params.appdata_dir;
      if (appdata_dir.empty())
      {
        appdata_dir = util::GetAppDataDir();
      }

      const auto temp_dir = appdata_dir / "imports" / ("tmp_" + NowIsoUtcForPath());
      util::EnsureDir(temp_dir);
      if (!ExtractZip(params.zip_path, temp_dir, &result.error))
      {
        return result;
      }

      const auto manifest_path = temp_dir / "manifest.json";
      const auto db_path = temp_dir / "template.db";
      std::error_code ec;
      if (!std::filesystem::exists(manifest_path, ec))
      {
        result.error = "manifest.json missing from template zip";
        return result;
      }
      if (!std::filesystem::exists(db_path, ec))
      {
        result.error = "template.db missing from template zip";
        return result;
      }

      const auto manifest_bytes = aw::util::ReadFileBytes(manifest_path);
      if (!manifest_bytes)
      {
        result.error = "failed to read manifest.json";
        return result;
      }
      const std::string manifest_text(reinterpret_cast<const char *>(manifest_bytes->data()),
                                      manifest_bytes->size());
      nlohmann::json manifest;
      try
      {
        manifest = aw::util::ParseJsonStrict(manifest_text);
      }
      catch (const std::exception &e)
      {
        result.error = e.what();
        return result;
      }
      if (!ValidateManifest(manifest, &result.error))
      {
        return result;
      }
      const std::string entry_page_id = manifest.value("entry_page_id", "");

      const auto workspace_dir =
          appdata_dir / "workspaces" / ("imported_" + NowIsoUtcForPath());
      util::EnsureDir(workspace_dir);
      const auto workspace_db = workspace_dir / "integritellent.db";
      std::filesystem::copy_file(db_path, workspace_db,
                                 std::filesystem::copy_options::overwrite_existing, ec);
      if (ec)
      {
        result.error = "failed to copy template db: " + ec.message();
        return result;
      }
      const auto manifest_copy = workspace_dir / "manifest.json";
      std::filesystem::copy_file(manifest_path, manifest_copy,
                                 std::filesystem::copy_options::overwrite_existing, ec);

      const auto adapters_src = temp_dir / "adapters";
      if (std::filesystem::exists(adapters_src, ec))
      {
        const auto adapters_dst = workspace_dir / "adapters";
        util::EnsureDir(adapters_dst);
        for (const auto &entry : std::filesystem::recursive_directory_iterator(adapters_src, ec))
        {
          if (ec)
          {
            result.error = "failed to read adapters";
            return result;
          }
          if (!entry.is_regular_file(ec))
          {
            continue;
          }
          const auto rel = entry.path().lexically_relative(adapters_src);
          const auto target = adapters_dst / rel;
          util::EnsureDir(target.parent_path());
          std::filesystem::copy_file(entry.path(), target,
                                     std::filesystem::copy_options::overwrite_existing, ec);
          if (ec)
          {
            result.error = "failed to copy adapters: " + ec.message();
            return result;
          }
        }
      }

      const auto active_workspace = appdata_dir / "workspace";
      if (params.activate)
      {
        const auto backup_dir =
            appdata_dir / ("workspace_backup_" + NowIsoUtcForPath());
        if (std::filesystem::exists(active_workspace, ec))
        {
          std::filesystem::rename(active_workspace, backup_dir, ec);
          if (ec)
          {
            result.error = "failed to backup active workspace: " + ec.message();
            return result;
          }
        }
        util::EnsureDir(active_workspace);
        const auto active_db = active_workspace / "integritellent.db";
        std::filesystem::copy_file(workspace_db, active_db,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        if (ec)
        {
          result.error = "failed to activate workspace db: " + ec.message();
          return result;
        }
        const auto adapters_dir = appdata_dir / "adapters";
        const auto adapters_backup = appdata_dir / ("adapters_backup_" + NowIsoUtcForPath());
        if (std::filesystem::exists(adapters_dir, ec))
        {
          std::filesystem::rename(adapters_dir, adapters_backup, ec);
          if (ec)
          {
            result.error = "failed to backup adapters: " + ec.message();
            return result;
          }
        }
        if (std::filesystem::exists(adapters_src, ec))
        {
          std::filesystem::copy(adapters_src, adapters_dir,
                                std::filesystem::copy_options::recursive |
                                    std::filesystem::copy_options::overwrite_existing,
                                ec);
          if (ec)
          {
            result.error = "failed to activate adapters: " + ec.message();
            return result;
          }
        }
      }

      result.ok = true;
      result.workspace_dir = workspace_dir;
      result.active_workspace_dir = active_workspace;
      result.entry_page_id = entry_page_id;
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
  }

} // namespace aw::integrations
