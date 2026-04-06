#pragma once

#include <string>

namespace aw::store {

class StoreApi;

bool SeedWorkspace(StoreApi& api, std::string* error);

}  // namespace aw::store
