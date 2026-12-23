#pragma once

#include <expected>
#include <optional>
#include <string>

#include "json.hpp"
#include "sample.hpp"
#include "sample_ring.hpp"

// Calibration of the flow meter and of NTC1. Collects runs and points in RAM until the next restart
// and proposes parameters; the client stores them with PUT /api/params. Only for the HTTP server
// task. Errors are messages for the user.
namespace net::calibration {

using Result = std::expected<void, std::string>;

// Body of GET /api/cal. "proposal" has the form of PUT /api/params, null if there is no result.
json::Ptr to_json(const brewlog::Sample &latest);

void start_flow(const brewlog::Sample &latest);
Result stop_flow(const brewlog::Sample &latest, float grams);
void remove_flow_run();

// Mean of the last seconds. `probe_c`: reading of another thermometer, empty = the probe input.
Result add_ntc_point(const brewlog::SampleRing &idle, std::optional<float> probe_c);
void remove_ntc_point();

}  // namespace net::calibration
