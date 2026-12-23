#pragma once

#include <memory>
#include <optional>
#include <string>

#include "cJSON.h"

// Small helpers around cJSON. They use the heap: core 0 only.
namespace json {

struct Deleter {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};
using Ptr = std::unique_ptr<cJSON, Deleter>;

// The shortest decimal number that reads back as the same float.
std::string number(float x);

// Adds null if `x` is not finite.
void add(cJSON *object, const char *name, float x);

// Adds null if empty.
void add(cJSON *object, const char *name, const std::optional<float> &x);

std::string print(const cJSON *node);

}  // namespace json
