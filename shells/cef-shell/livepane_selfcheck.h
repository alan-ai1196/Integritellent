#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "include/cef_app.h"

namespace aw::runner
{

bool RunLivePaneSelfcheck(const CefMainArgs &main_args,
                          CefRefPtr<CefApp> app,
                          const std::optional<std::filesystem::path> &out_dir,
                          std::string *summary,
                          std::string *error);

} // namespace aw::runner
