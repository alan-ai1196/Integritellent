#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "sqlite3.h"

namespace aw::runner
{

struct ScopedSqlite
{
  sqlite3 *db = nullptr;
  ~ScopedSqlite();
};

int64_t NowUnixMs();
std::string NowIsoUtc();
uint64_t CurrentProcessIdPortable();

bool OpenSqlite(const std::filesystem::path &path,
                int flags,
                sqlite3 **out,
                std::string *error);

bool SetAppDataForRun(const std::filesystem::path &run_root);
std::filesystem::path DefaultOutDir();
std::filesystem::path MakeRunRoot(const std::filesystem::path &out_dir,
                                  const std::string &tag);

} // namespace aw::runner
