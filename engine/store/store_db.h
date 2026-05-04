#pragma once

#include <filesystem>
#include <string>

struct sqlite3;

namespace aw::store
{

  struct StoreDbConfig
  {
    std::filesystem::path db_path;
    int busy_timeout_ms = 4000;
  };

  struct StoreDbOpenResult
  {
    bool ok = false;
    bool recovered_from_corruption = false;
    std::string error;
  };

  std::filesystem::path GetDefaultWorkspaceDbPath();
  int GetLatestSchemaVersion();

  class StoreDb
  {
  public:
    explicit StoreDb(StoreDbConfig config);
    ~StoreDb();

    StoreDb(const StoreDb &) = delete;
    StoreDb &operator=(const StoreDb &) = delete;

    StoreDbOpenResult Open();
    void Close();

    sqlite3 *db() const { return db_; }
    const std::filesystem::path &path() const { return config_.db_path; }

  private:
    bool InitPragmas(std::string *error);
    bool BootstrapMetaTables(std::string *error);
    bool RunMigrations(std::string *error);
    bool ApplyMigration(int version, const char *name, const std::string &sql,
                        std::string *error);
    bool HasSchemaVersion(int version, bool *out, std::string *error) const;
    bool InsertSchemaVersion(int version, std::string *error);
    int CurrentSchemaVersion(std::string *error) const;
    bool BackupCorruptDb(std::string *error);

    StoreDbConfig config_;
    sqlite3 *db_ = nullptr;
  };

} // namespace aw::store
