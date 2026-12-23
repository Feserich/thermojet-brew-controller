#pragma once

#include <expected>
#include <string>

#include "json.hpp"
#include "params.hpp"

namespace config {

// {"group": {"name": value, ...}, ...}
json::Ptr to_json(const Params &p);

// [{"group", "name", "unit", "default", "min", "max"}, ...], from which the web form is built
json::Ptr schema_json();

// `base` with the values from `root` (same form as to_json, may be partial). All or nothing: an
// unknown name or a value out of range is an error, with a message for the user.
std::expected<Params, std::string> from_json(const cJSON *root, const Params &base);

}  // namespace config
