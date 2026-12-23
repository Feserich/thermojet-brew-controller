#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "csv.hpp"
#include "params.hpp"
#include "sample.hpp"

// Brew log file: FileHeader, meta data as JSON, samples.
namespace brewlog {

struct FileCloser {
    void operator()(FILE *f) const { std::fclose(f); }
};
using File = std::unique_ptr<FILE, FileCloser>;

struct FileHeader {
    static constexpr uint32_t kMagic = 0x4C474153;  // "SAGL"
    static constexpr uint16_t kVersion = 1;         // of the layout, not of the field list

    uint32_t magic = kMagic;
    uint16_t version = kVersion;
    uint16_t sample_bytes = sizeof(Sample);
    uint32_t meta_bytes = 0;
    uint32_t samples = 0;
    uint32_t start_ms = 0;  // SOL1 on, same clock as Sample::t_ms
    uint32_t stop_ms = 0;   // SOL1 off
    int64_t start_unix = 0;  // start_ms in seconds since 1970 UTC, 0 = clock was not set
};
static_assert(sizeof(FileHeader) == 32);

// {"firmware", "params", "fields"}
std::string meta_json(std::string_view firmware, const config::Params &params);

// Fills in meta_bytes.
bool write_header(FILE *file, FileHeader header, std::string_view meta);

// Empty if this is not a log file of a known version. Afterwards the meta data follows.
std::optional<FileHeader> read_header(FILE *file);

// Call it after read_header. Empty on errors.
std::optional<std::string> read_meta(FILE *file, const FileHeader &header);

// The whole file, with the time relative to the start of the brew. The sink is not called if the
// file is damaged. False on errors, or if the sink stops.
bool export_csv(FILE *file, const Sink &sink);

}  // namespace brewlog
