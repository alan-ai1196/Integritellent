#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "include/cef_app.h"

namespace aw::runner
{

bool RunQuickResumeSelfcheck(const CefMainArgs &main_args,
                             CefRefPtr<CefApp> app,
                             const std::optional<std::filesystem::path> &out_dir,
                             std::string *report,
                             std::string *error);

} // namespace aw::runner
