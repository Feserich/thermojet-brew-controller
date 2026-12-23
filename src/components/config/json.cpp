#include "json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace json {

std::string number(float x)
{
    char text[24];
    for (int digits = 6; digits <= 9; digits++) {  // 9 digits are always exact
        std::snprintf(text, sizeof(text), "%.*g", digits, static_cast<double>(x));
        if (std::strtof(text, nullptr) == x) {
            break;
        }
    }
    return text;
}

void add(cJSON *object, const char *name, float x)
{
    if (std::isfinite(x)) {
        cJSON_AddRawToObject(object, name, number(x).c_str());
    } else {
        cJSON_AddNullToObject(object, name);
    }
}

void add(cJSON *object, const char *name, const std::optional<float> &x)
{
    if (x) {
        add(object, name, *x);
    } else {
        cJSON_AddNullToObject(object, name);
    }
}

std::string print(const cJSON *node)
{
    char *text = cJSON_PrintUnformatted(node);
    std::string result = text ? text : "";
    cJSON_free(text);
    return result;
}

}  // namespace json
