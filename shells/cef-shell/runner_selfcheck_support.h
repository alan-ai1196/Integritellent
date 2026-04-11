#pragma once

#include <filesystem>
#include <string>

#include "include/cef_app.h"

namespace aw::runner
{

std::string NowIsoUtcForLog();

bool PrepareSelfcheckRunRoot(const std::string &selfcheck_name,
                             std::filesystem::path *base,
                             std::string *error);

bool ConfigureRunnerCefSettings(CefSettings *settings,
                                const std::filesystem::path &cache_dir,
                                std::string *error);

class ScopedEnvVar
{
public:
  ScopedEnvVar(std::wstring name, std::wstring value);
  ~ScopedEnvVar();

private:
  std::wstring name_;
  std::wstring old_value_;
  bool had_old_ = false;
};

std::string PathToUtf8(const std::filesystem::path &path);
std::string PathToFileUrl(const std::filesystem::path &path);

bool ReadFileToString(const std::filesystem::path &path,
                      std::string *out,
                      std::string *error);

bool WriteFileToString(const std::filesystem::path &path,
                       const std::string &data,
                       std::string *error);

bool CopyDirectoryRecursive(const std::filesystem::path &src,
                            const std::filesystem::path &dst,
                            std::string *error);

void RemoveIfExists(const std::filesystem::path &path);

} // namespace aw::runner
