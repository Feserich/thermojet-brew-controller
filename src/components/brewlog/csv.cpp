#include "csv.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace brewlog {

namespace {

constexpr size_t kFlushBytes = 4096;
constexpr size_t kMaxRowBytes = 512;  // only to reserve memory
constexpr int kMaxDecimals = 9;
constexpr std::string_view kTimeField = "t_ms";

template <typename T>
T load(const std::byte *p)
{
    T value;
    std::memcpy(&value, p, sizeof(value));
    return value;
}

void append_float(std::string &out, double x, int decimals)
{
    if (!std::isfinite(x)) {
        return;
    }
    char text[64];
    const int n = std::snprintf(text, sizeof(text), "%.*f", decimals, x);
    out.append(text, std::min<size_t>(n, sizeof(text) - 1));
}

void append_value(std::string &out, const Column &c, const std::byte *sample)
{
    const std::byte *p = sample + c.offset;
    switch (c.type) {
    case Type::U8:
        out += std::to_string(load<uint8_t>(p));
        break;
    case Type::U32:
        out += std::to_string(load<uint32_t>(p));
        break;
    case Type::F32:
        append_float(out, static_cast<double>(load<float>(p)), c.decimals);
        break;
    }
}

std::optional<Type> type_from(const char *name)
{
    if (!name) {
        return std::nullopt;
    }
    const std::string_view s = name;
    if (s == "u8") {
        return Type::U8;
    }
    if (s == "u32") {
        return Type::U32;
    }
    if (s == "f32") {
        return Type::F32;
    }
    return std::nullopt;
}

}  // namespace

std::vector<Column> columns()
{
    std::vector<Column> result;
    for (const Field &f : fields()) {
        result.push_back({std::string(f.name), f.type, f.offset, f.decimals});
    }
    return result;
}

std::optional<std::vector<Column>> columns_from_json(const cJSON *fields, size_t sample_bytes)
{
    std::vector<Column> result;
    size_t offset = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, fields) {
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "name"));
        const auto type =
            type_from(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "type")));
        const cJSON *decimals = cJSON_GetObjectItemCaseSensitive(item, "decimals");
        if (!name || !type || !cJSON_IsNumber(decimals)) {
            return std::nullopt;
        }
        result.push_back({name, *type, offset, std::clamp(decimals->valueint, 0, kMaxDecimals)});
        offset += size_of(*type);
    }
    if (result.empty() || offset != sample_bytes || result.front().name != kTimeField ||
        result.front().type != Type::U32) {
        return std::nullopt;
    }
    return result;
}

CsvWriter::CsvWriter(std::vector<Column> columns, uint32_t t0_ms, Sink sink)
    : columns_(std::move(columns)), t0_ms_(t0_ms), sink_(std::move(sink))
{
    text_.reserve(kFlushBytes + kMaxRowBytes);
    text_ = "t_s";
    for (const Column &c : columns_) {
        text_ += ',';
        text_ += c.name;
    }
    text_ += '\n';
}

bool CsvWriter::row(const std::byte *sample)
{
    // The difference is right even if the counter has wrapped in between.
    const auto dt_ms = static_cast<int32_t>(load<uint32_t>(sample) - t0_ms_);
    append_float(text_, dt_ms * 1e-3, 3);
    for (const Column &c : columns_) {
        text_ += ',';
        append_value(text_, c, sample);
    }
    text_ += '\n';
    return text_.size() < kFlushBytes || finish();
}

bool CsvWriter::finish()
{
    const bool ok = text_.empty() || sink_(text_);
    text_.clear();
    return ok;
}

}  // namespace brewlog
