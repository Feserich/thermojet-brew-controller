#pragma once

#include "esp_err.h"

#include "sample.hpp"
#include "sample_ring.hpp"

// Collects the samples in PSRAM and stores every brew as a file.
namespace log_task {

// The file system must be mounted. `flash_write_allowed` is asked before every flash write.
esp_err_t start(bool (*flash_write_allowed)());

// For `ctl`: never blocks. Samples from before start() are kept as far as they fit.
void push(const brewlog::Sample &sample);

// False from the start of a brew until its log is stored. A restart would lose it. Any task.
bool all_stored();

// The latest sample, t_ms = 0 if there is none yet. Any task.
brewlog::Sample latest();

// The last 30 min at 2 Hz. Any task.
const brewlog::SampleRing &idle();

}  // namespace log_task
