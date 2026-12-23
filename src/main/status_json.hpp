#pragma once

#include "ctl.hpp"
#include "json.hpp"

const char *name(sigproc::ZcMode mode);

// Body of GET /api/status. Values that are not available are null.
json::Ptr status_json(const ctl::Inputs &in);
