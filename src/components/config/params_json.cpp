#include "params_json.hpp"

namespace config {

json::Ptr to_json(const Params &p)
{
    json::Ptr root{cJSON_CreateObject()};
    for (const Field &f : fields()) {
        // The names come from string literals, so data() is terminated.
        cJSON *group = cJSON_GetObjectItemCaseSensitive(root.get(), f.group.data());
        if (!group) {
            group = cJSON_AddObjectToObject(root.get(), f.group.data());
        }
        json::add(group, f.name.data(), p.*f.member);
    }
    return root;
}

json::Ptr schema_json()
{
    json::Ptr root{cJSON_CreateArray()};
    for (const Field &f : fields()) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddItemToArray(root.get(), o);
        cJSON_AddStringToObject(o, "group", f.group.data());
        cJSON_AddStringToObject(o, "name", f.name.data());
        cJSON_AddStringToObject(o, "unit", f.unit.data());
        json::add(o, "default", f.default_value());
        json::add(o, "min", f.min);
        json::add(o, "max", f.max);
    }
    return root;
}

std::expected<Params, std::string> from_json(const cJSON *root, const Params &base)
{
    if (!cJSON_IsObject(root)) {
        return std::unexpected("expected an object");
    }
    Params p = base;
    const cJSON *group;
    cJSON_ArrayForEach(group, root) {
        if (!cJSON_IsObject(group)) {
            return std::unexpected(std::string(group->string) + ": expected an object");
        }
        const cJSON *item;
        cJSON_ArrayForEach(item, group) {
            const std::string name = std::string(group->string) + "." + item->string;
            const Field *f = find_field(group->string, item->string);
            if (!f) {
                return std::unexpected(name + ": unknown parameter");
            }
            const float value = static_cast<float>(item->valuedouble);
            if (!cJSON_IsNumber(item) || !f->accepts(value)) {
                return std::unexpected(name + ": must be a number from " + json::number(f->min) +
                                       " to " + json::number(f->max));
            }
            p.*f->member = value;
        }
    }
    return p;
}

}  // namespace config
