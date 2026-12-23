#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

// Tunable parameters. The field table in params.cpp drives validation, NVS, JSON and the web form.
// To add one: a member with its default here and a line in the table.
namespace config {

struct Params {
    // cal: NTC beta models (docs/firmware_plan.md §6.2) and flow meter
    float ntc1_beta_k = 3884.0f;
    float ntc1_r25_ohm = 48600.0f;
    // NTC1 -> puck temperature, see sigproc::NtcMap. All 0 = not calibrated.
    float ntc1_map_offset = 0.0f;
    float ntc1_map_slope = 0.0f;
    float ntc1_map_curve = 0.0f;
    float probe_beta_k = 3884.0f;
    float probe_r25_ohm = 48600.0f;
    float probe_vref_v = 3.30f;  // Nano 3V3, reference of the probe divider
    float flow_ppml = 0.0f;      // pulses per ml, 0 = not calibrated
};

struct Field {
    std::string_view group;
    std::string_view name;  // identifies the stored value: a rename resets it to the default
    std::string_view unit;
    float Params::*member;
    float min;
    float max;

    constexpr float default_value() const { return Params{}.*member; }

    // False for NAN and infinity as well.
    constexpr bool accepts(float x) const { return x >= min && x <= max; }
};

std::span<const Field> fields();
const Field *find_field(std::string_view group, std::string_view name);
bool valid(const Params &p);

// Binary form for NVS: a header with CRC, then one (name hash, value) pair per field. Fields can
// therefore be added and removed between firmware versions without losing the others.
inline constexpr size_t kBlobHeaderBytes = 12;
inline constexpr size_t kBlobEntryBytes = 8;
size_t blob_size();

// Returns the used size, 0 if `out` is smaller than blob_size().
size_t encode(const Params &p, std::span<std::byte> out);

// Missing and out-of-range fields get their default. Empty if the blob is damaged.
std::optional<Params> decode(std::span<const std::byte> blob);

}  // namespace config
