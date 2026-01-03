#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace aw::util {

enum class UiRootPriority {
  kP1,
  kP2,
  kP3,
  kP4,
};

struct UiRootResolution {
  std::filesystem::path path;
  UiRootPriority priority = UiRootPriority::kP4;
  bool portable_ui = false;
};

struct TemplatesDirResolution {
  std::filesystem::path path;
  UiRootPriority priority = UiRootPriority::kP4;
};

struct AppDataMigrationResult {
  bool performed = false;
  bool skipped_both_present = false;
  std::filesystem::path legacy_root;
  std::filesystem::path canonical_root;
  std::vector<std::string> copied;
  std::vector<std::string> errors;
};

std::wstring GetExePath();
std::wstring GetExeDir();
std::wstring GetAppDataRoot();

UiRootResolution GetUiRootResolution();
std::wstring GetUiRootDir();
std::string UiRootPriorityLabel(UiRootPriority priority);

TemplatesDirResolution GetTemplatesDirResolution();
std::wstring GetTemplatesDir();

std::filesystem::path GetRepoRootDir();
bool IsDevUiForced();

const AppDataMigrationResult& GetAppDataMigrationResult();
void LogAppDataMigrationStatus();

}  // namespace aw::util
