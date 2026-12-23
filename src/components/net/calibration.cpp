#include "calibration.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include "flow_cal.hpp"
#include "ntc_map.hpp"
#include "params.hpp"
#include "params_json.hpp"

namespace net::calibration {

namespace {

constexpr uint32_t kAverageMs = 5'000;
constexpr uint32_t kMinSamples = 8;  // of 10, the ring has 2 per second
constexpr size_t kMaxPoints = 8;

struct Point {
    sigproc::NtcPoint mean;
    float spread_k;  // of NTC1: highest - lowest value
};

sigproc::FlowCalibration s_flow;
std::vector<Point> s_points;

// Of the values that are available.
class Statistics {
public:
    void add(float x)
    {
        if (!std::isfinite(x)) {
            return;
        }
        low_ = count_ ? std::min(low_, x) : x;
        high_ = count_ ? std::max(high_, x) : x;
        sum_ += x;
        count_++;
    }

    bool enough() const { return count_ >= kMinSamples; }
    float mean() const { return sum_ / static_cast<float>(count_); }
    float spread() const { return high_ - low_; }

private:
    float sum_ = 0;
    float low_ = 0;
    float high_ = 0;
    uint32_t count_ = 0;
};

std::optional<sigproc::NtcMap> fit()
{
    std::vector<sigproc::NtcPoint> points;
    for (const Point &p : s_points) {
        points.push_back(p.mean);
    }
    return sigproc::fit_ntc_map(points);
}

// Null if a value is outside the limits of its parameter.
json::Ptr proposal(std::initializer_list<std::pair<const char *, float>> values)
{
    json::Ptr root{cJSON_CreateObject()};
    cJSON *group = cJSON_AddObjectToObject(root.get(), "cal");
    for (const auto &[name, value] : values) {
        const config::Field *field = config::find_field("cal", name);
        if (!field || !field->accepts(value)) {
            return json::Ptr{cJSON_CreateNull()};
        }
        json::add(group, name, value);
    }
    return root;
}

json::Ptr flow_json(uint32_t total)
{
    json::Ptr root{cJSON_CreateObject()};
    cJSON_AddBoolToObject(root.get(), "running", s_flow.running());
    cJSON_AddNumberToObject(root.get(), "pulses", s_flow.pulses(total));
    cJSON *runs = cJSON_AddArrayToObject(root.get(), "runs");
    for (const auto &run : s_flow.runs()) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddItemToArray(runs, o);
        cJSON_AddNumberToObject(o, "pulses", run.pulses);
        json::add(o, "grams", run.grams);
        json::add(o, "ppml", run.ppml());
    }
    const auto ppml = s_flow.ppml();
    cJSON_AddItemToObject(root.get(), "proposal",
                          (ppml ? proposal({{"flow_ppml", *ppml}}) : json::Ptr{cJSON_CreateNull()})
                              .release());
    return root;
}

json::Ptr ntc1_json()
{
    json::Ptr root{cJSON_CreateObject()};
    cJSON *points = cJSON_AddArrayToObject(root.get(), "points");
    for (const Point &p : s_points) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddItemToArray(points, o);
        json::add(o, "ntc1_c", p.mean.ntc_c);
        json::add(o, "ntc1_spread_k", p.spread_k);
        json::add(o, "probe_c", p.mean.probe_c);
    }
    const auto map = fit();
    cJSON_AddItemToObject(root.get(), "proposal",
                          (map ? proposal({{"ntc1_map_offset", map->offset_k},
                                           {"ntc1_map_slope", map->slope},
                                           {"ntc1_map_curve", map->curve}})
                               : json::Ptr{cJSON_CreateNull()})
                              .release());
    return root;
}

}  // namespace

json::Ptr to_json(const brewlog::Sample &latest)
{
    json::Ptr root{cJSON_CreateObject()};
    cJSON_AddItemToObject(root.get(), "flow", flow_json(latest.flow_pulses).release());
    cJSON_AddItemToObject(root.get(), "ntc1", ntc1_json().release());
    return root;
}

void start_flow(const brewlog::Sample &latest)
{
    s_flow.start(latest.flow_pulses);
}

Result stop_flow(const brewlog::Sample &latest, float grams)
{
    if (!s_flow.running()) {
        return std::unexpected("no flow calibration is running");
    }
    if (s_flow.pulses(latest.flow_pulses) < sigproc::FlowCalibration::kMinPulses) {
        return std::unexpected("too few pulses from the flow meter");
    }
    if (!s_flow.stop(latest.flow_pulses, grams)) {
        return std::unexpected("too many runs, remove one first");
    }
    return {};
}

void remove_flow_run()
{
    s_flow.remove_last();
}

Result add_ntc_point(const brewlog::SampleRing &idle, std::optional<float> probe_c)
{
    if (s_points.size() >= kMaxPoints) {
        return std::unexpected("too many points, remove one first");
    }
    Statistics ntc1;
    Statistics probe;
    brewlog::Sample newest;
    const uint32_t end = idle.end();
    if (end > 0 && idle.read(end - 1, newest)) {
        brewlog::Sample s;
        for (uint32_t i = end; i > idle.begin() && idle.read(i - 1, s); i--) {
            if (newest.t_ms - s.t_ms >= kAverageMs) {
                break;
            }
            ntc1.add(s.ntc1_c);
            probe.add(s.probe_c);
        }
    }
    if (!ntc1.enough()) {
        return std::unexpected("no steady reading from NTC1");
    }
    if (!probe_c && !probe.enough()) {
        return std::unexpected("the probe is not connected");
    }
    s_points.push_back({{ntc1.mean(), probe_c ? *probe_c : probe.mean()}, ntc1.spread()});
    return {};
}

void remove_ntc_point()
{
    if (!s_points.empty()) {
        s_points.pop_back();
    }
}

}  // namespace net::calibration
