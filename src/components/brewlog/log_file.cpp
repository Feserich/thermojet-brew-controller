#include "log_file.hpp"

#include <algorithm>
#include <vector>

#include "params_json.hpp"

namespace brewlog {

namespace {

constexpr uint32_t kMaxMetaBytes = 32 * 1024;
constexpr size_t kReadSamples = 16;

}  // namespace

std::string meta_json(std::string_view firmware, const config::Params &params)
{
    const json::Ptr root{cJSON_CreateObject()};
    cJSON_AddStringToObject(root.get(), "firmware", std::string(firmware).c_str());
    cJSON_AddItemToObject(root.get(), "params", config::to_json(params).release());
    cJSON_AddItemToObject(root.get(), "fields", fields_json().release());
    return json::print(root.get());
}

bool write_header(FILE *file, FileHeader header, std::string_view meta)
{
    header.meta_bytes = static_cast<uint32_t>(meta.size());
    return std::fwrite(&header, sizeof(header), 1, file) == 1 &&
           std::fwrite(meta.data(), 1, meta.size(), file) == meta.size();
}

std::optional<FileHeader> read_header(FILE *file)
{
    FileHeader h;
    if (std::fread(&h, sizeof(h), 1, file) != 1 || h.magic != FileHeader::kMagic ||
        h.version != FileHeader::kVersion || h.sample_bytes == 0 || h.meta_bytes > kMaxMetaBytes) {
        return std::nullopt;
    }
    return h;
}

std::optional<std::string> read_meta(FILE *file, const FileHeader &header)
{
    std::string meta(header.meta_bytes, '\0');
    if (std::fread(meta.data(), 1, meta.size(), file) != meta.size()) {
        return std::nullopt;
    }
    return meta;
}

bool export_csv(FILE *file, const Sink &sink)
{
    const auto header = read_header(file);
    if (!header) {
        return false;
    }
    const auto meta = read_meta(file, *header);
    if (!meta) {
        return false;
    }
    const json::Ptr root{cJSON_ParseWithLength(meta->data(), meta->size())};
    auto columns = columns_from_json(cJSON_GetObjectItemCaseSensitive(root.get(), "fields"),
                                     header->sample_bytes);
    if (!columns) {
        return false;
    }

    CsvWriter csv{std::move(*columns), header->start_ms, sink};
    std::vector<std::byte> samples(kReadSamples * header->sample_bytes);
    for (uint32_t remaining = header->samples; remaining > 0;) {
        const size_t n = std::min<size_t>(remaining, kReadSamples);
        if (std::fread(samples.data(), header->sample_bytes, n, file) != n) {
            return false;
        }
        for (size_t i = 0; i < n; i++) {
            if (!csv.row(&samples[i * header->sample_bytes])) {
                return false;
            }
        }
        remaining -= n;
    }
    return csv.finish();
}

}  // namespace brewlog
