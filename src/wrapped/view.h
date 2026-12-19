#pragma once
#include <set>
#include <string>

#include "core/json.h"

namespace ly::wrapped {

Json wrapped_view(const Json& raw, const std::set<std::string>& hidden, const Json& vlog);

}
