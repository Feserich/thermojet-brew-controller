#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sample.hpp"

// CSV export. Uses the heap: core 0 only.
namespace brewlog {

struct Column {
    std::string name;
    Type type;
    size_t offset;
    int decimals;
};

// Columns of the current Sample.
std::vector<Column> columns();

// Columns from the field list of a log file, which may come from another firmware version. Empty if
// it is not valid or does not match the sample size.
std::optional<std::vector<Column>> columns_from_json(const cJSON *fields, size_t sample_bytes);

// Receives the text in pieces. Returns false to stop.
using Sink = std::function<bool(std::string_view)>;

// First column: t_s, the time relative to t0_ms. Then all fields. Values that are not available are
// empty.
class CsvWriter {
public:
    CsvWriter(std::vector<Column> columns, uint32_t t0_ms, Sink sink);

    // One sample in its binary form. False: stop, the sink does not want more.
    bool row(const std::byte *sample);

    // Write what is left.
    bool finish();

private:
    std::vector<Column> columns_;
    uint32_t t0_ms_;
    Sink sink_;
    std::string text_;
};

}  // namespace brewlog
