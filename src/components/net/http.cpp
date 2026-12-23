#include "http.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

#include "esp_app_desc.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "board_nano_esp32.hpp"
#include "calibration.hpp"
#include "clock.hpp"
#include "csv.hpp"
#include "live.hpp"
#include "log_file.hpp"
#include "log_store.hpp"
#include "ntp.hpp"
#include "ota.hpp"
#include "params_json.hpp"
#include "raw_capture.hpp"
#include "settings_store.hpp"
#include "store.hpp"
#include "wifi.hpp"

extern const char setup_html[] asm("_binary_setup_html_start");

namespace net::http {

namespace {

constexpr char TAG[] = "http";

constexpr BaseType_t kCore = 0;
constexpr unsigned kPriority = 5;
constexpr size_t kStackBytes = 8192;

constexpr size_t kMaxJsonBytes = 8 * 1024;
constexpr size_t kMaxFileBytes = 512 * 1024;
constexpr size_t kChunkBytes = 2048;
constexpr uint32_t kRestartDelayMs = 500;  // lets the last response leave

constexpr char kWwwRoot[] = "/littlefs/";
constexpr char kUploadPath[] = "/littlefs/.upload";
constexpr std::string_view kWwwUri = "/api/www/";
constexpr std::string_view kLogsUri = "/api/logs/";

constinit Hooks s_hooks{};
constinit Settings *s_settings = nullptr;
constinit uint32_t s_boot_id = 0;  // random, tells clients that the device has restarted

using brewlog::File;

esp_err_t send_json(httpd_req_t *req, const cJSON *node)
{
    const std::string body = json::print(node);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body.data(), body.size());
}

// Answers with an error. The rest of the body is read first: closing the connection instead would
// discard the answer at the client.
esp_err_t refuse(httpd_req_t *req, const char *status, const std::string &message)
{
    std::vector<char> rest(kChunkBytes);
    while (httpd_req_recv(req, rest.data(), rest.size()) > 0) {
    }
    httpd_resp_set_status(req, status);
    const json::Ptr root{cJSON_CreateObject()};
    cJSON_AddStringToObject(root.get(), "error", message.c_str());
    return send_json(req, root.get());
}

// Seconds since 1970 UTC, null if the clock was not set.
void add_time(cJSON *object, const char *name, int64_t unix_s)
{
    if (brewlog::clock_is_set(unix_s)) {
        cJSON_AddNumberToObject(object, name, static_cast<double>(unix_s));
    } else {
        cJSON_AddNullToObject(object, name);
    }
}

esp_err_t send_ok(httpd_req_t *req)
{
    httpd_resp_set_status(req, HTTPD_204);
    return httpd_resp_send(req, nullptr, 0);
}

bool authorized(httpd_req_t *req)
{
    char value[128];
    return httpd_req_get_hdr_value_str(req, "Authorization", value, sizeof(value)) == ESP_OK &&
           token_matches(value, s_settings->token.view());
}

using Handler = esp_err_t (*)(httpd_req_t *);

// For requests that change something, but only in RAM: also allowed during a brew.
template <Handler kHandler>
esp_err_t authenticate(httpd_req_t *req)
{
    if (!authorized(req)) {
        return refuse(req, "401 Unauthorized", "wrong or missing API token");
    }
    return kHandler(req);
}

// For every request that writes to the flash.
// kFromSetup: the password of the setup access point is enough, no token needed.
template <Handler kHandler, bool kFromSetup = false>
esp_err_t protect(httpd_req_t *req)
{
    if (!(kFromSetup && wifi::provisioning()) && !authorized(req)) {
        return refuse(req, "401 Unauthorized", "wrong or missing API token");
    }
    if (!s_hooks.flash_write_allowed()) {
        return refuse(req, "409 Conflict", "not during a brew");
    }
    return kHandler(req);
}

std::optional<std::string> read_body(httpd_req_t *req, size_t max)
{
    if (req->content_len == 0 || req->content_len > max) {
        return std::nullopt;
    }
    std::string body(req->content_len, '\0');
    for (size_t done = 0; done < body.size();) {
        const int n = httpd_req_recv(req, &body[done], body.size() - done);
        if (n <= 0) {
            return std::nullopt;
        }
        done += n;
    }
    return body;
}

json::Ptr read_json(httpd_req_t *req)
{
    const auto body = read_body(req, kMaxJsonBytes);
    return json::Ptr{body ? cJSON_ParseWithLength(body->data(), body->size()) : nullptr};
}

// --- status ---------------------------------------------------------------------------------

esp_err_t get_status(httpd_req_t *req)
{
    return send_json(req, s_hooks.status().get());
}

const char *image_state()
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK) {
        return "valid";  // flashed over USB, never updated
    }
    return state == ESP_OTA_IMG_PENDING_VERIFY ? "pending" : "valid";
}

esp_err_t get_diag(httpd_req_t *req)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *rejected = esp_ota_get_last_invalid_partition();
    char sha[17];
    esp_app_get_elf_sha256(sha, sizeof(sha));

    const json::Ptr root{cJSON_CreateObject()};
    cJSON *o = root.get();
    cJSON_AddStringToObject(o, "version", app->version);
    cJSON_AddStringToObject(o, "elf_sha256", sha);
    cJSON_AddStringToObject(o, "partition", esp_ota_get_running_partition()->label);
    cJSON_AddStringToObject(o, "image_state", image_state());
    if (rejected) {
        cJSON_AddStringToObject(o, "rejected_partition", rejected->label);
    } else {
        cJSON_AddNullToObject(o, "rejected_partition");
    }
    cJSON_AddNumberToObject(o, "boot_id", s_boot_id);
    cJSON_AddNumberToObject(o, "reset_reason", esp_reset_reason());
    cJSON_AddNumberToObject(o, "uptime_s", static_cast<double>(esp_timer_get_time() / 1'000'000));
    add_time(o, "time_unix", std::time(nullptr));
    cJSON_AddNumberToObject(o, "rssi_dbm", wifi::rssi());
    cJSON_AddNumberToObject(o, "heap_free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "heap_min", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    cJSON_AddNumberToObject(o, "psram_free", heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    return send_json(req, o);
}

// --- parameters -----------------------------------------------------------------------------

esp_err_t get_params(httpd_req_t *req)
{
    return send_json(req, config::to_json(config::params()).get());
}

esp_err_t get_schema(httpd_req_t *req)
{
    return send_json(req, config::schema_json().get());
}

esp_err_t put_params(httpd_req_t *req)
{
    const auto p = config::from_json(read_json(req).get(), config::params());
    if (!p) {
        return refuse(req, HTTPD_400, p.error());
    }
    if (config::set_params(*p) != ESP_OK) {
        return refuse(req, HTTPD_500, "could not store the parameters");
    }
    return get_params(req);
}

// --- calibration ----------------------------------------------------------------------------

esp_err_t get_cal(httpd_req_t *req)
{
    return send_json(req, calibration::to_json(s_hooks.latest()).get());
}

esp_err_t send_result(httpd_req_t *req, const calibration::Result &result)
{
    return result ? get_cal(req) : refuse(req, "409 Conflict", result.error());
}

// The number `name` in the body, empty if it is missing.
std::optional<float> read_number(httpd_req_t *req, const char *name)
{
    const json::Ptr root = read_json(req);
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root.get(), name);
    const float value = cJSON_IsNumber(item) ? static_cast<float>(item->valuedouble) : NAN;
    return std::isfinite(value) ? std::optional(value) : std::nullopt;
}

esp_err_t start_flowcal(httpd_req_t *req)
{
    calibration::start_flow(s_hooks.latest());
    return get_cal(req);
}

// Body: {"grams": weight of the water}
esp_err_t stop_flowcal(httpd_req_t *req)
{
    const auto grams = read_number(req, "grams");
    if (!grams || *grams <= 0.0f) {
        return refuse(req, HTTPD_400, "grams: must be a number above 0");
    }
    return send_result(req, calibration::stop_flow(s_hooks.latest(), *grams));
}

esp_err_t delete_flowcal_run(httpd_req_t *req)
{
    calibration::remove_flow_run();
    return get_cal(req);
}

// Body: empty, or {"probe_c": reading of another thermometer}
esp_err_t post_ntc_point(httpd_req_t *req)
{
    std::optional<float> probe_c;
    if (req->content_len > 0) {
        probe_c = read_number(req, "probe_c");
        if (!probe_c || *probe_c < 0.0f || *probe_c > 120.0f) {
            return refuse(req, HTTPD_400, "probe_c: must be a number from 0 to 120");
        }
    }
    return send_result(req, calibration::add_ntc_point(s_hooks.idle(), probe_c));
}

esp_err_t delete_ntc_point(httpd_req_t *req)
{
    calibration::remove_ntc_point();
    return get_cal(req);
}

// --- network settings -----------------------------------------------------------------------

esp_err_t get_net(httpd_req_t *req)
{
    const json::Ptr root{cJSON_CreateObject()};
    cJSON_AddStringToObject(root.get(), "hostname", s_settings->hostname.c_str());
    cJSON_AddStringToObject(root.get(), "ssid", s_settings->ssid.c_str());
    cJSON_AddStringToObject(root.get(), "ntp_server", s_settings->ntp_server.c_str());
    cJSON_AddBoolToObject(root.get(), "token_needed", !wifi::provisioning());
    return send_json(req, root.get());
}

esp_err_t put_net(httpd_req_t *req)
{
    const auto s = settings_from_json(read_json(req).get(), *s_settings);
    if (!s) {
        return refuse(req, HTTPD_400, s.error());
    }
    if (save_settings(*s) != ESP_OK) {
        return refuse(req, HTTPD_500, "could not store the settings");
    }
    *s_settings = *s;
    const esp_err_t err = send_ok(req);
    ESP_ERROR_CHECK_WITHOUT_ABORT(ntp::use(s->ntp_server.view()));
    wifi::apply(*s);  // after the answer: this may end the connection
    return err;
}

// --- brew logs ------------------------------------------------------------------------------

struct LogUri {
    uint32_t id = 0;
    std::string_view suffix;  // after the number
};

std::optional<LogUri> parse_log_uri(std::string_view uri)
{
    uri = uri.substr(kLogsUri.size());
    LogUri result;
    const char *end = uri.data() + uri.size();
    const auto [rest, error] = std::from_chars(uri.data(), end, result.id);
    if (error != std::errc{}) {
        return std::nullopt;
    }
    result.suffix = {rest, end};
    return result;
}

// Sends the pieces of a CSV file as the response.
class CsvResponse {
public:
    explicit CsvResponse(httpd_req_t *req) : req_(req) {}

    brewlog::Sink sink()
    {
        return [this](std::string_view text) {
            if (!started_) {
                httpd_resp_set_type(req_, "text/csv");
                httpd_resp_set_hdr(req_, "Content-Disposition", "attachment");  // the web UI sets the name
                httpd_resp_set_hdr(req_, "Cache-Control", "no-store");
                started_ = true;
            }
            return httpd_resp_send_chunk(req_, text.data(), text.size()) == ESP_OK;
        };
    }

    // `ok`: result of the export
    esp_err_t finish(bool ok)
    {
        if (ok) {
            return httpd_resp_send_chunk(req_, nullptr, 0);
        }
        // Once the response has begun, the client only notices an error if the connection closes.
        return started_ ? ESP_FAIL : refuse(req_, HTTPD_500, "the log is damaged");
    }

private:
    httpd_req_t *req_;
    bool started_ = false;
};

esp_err_t get_logs(httpd_req_t *req)
{
    const json::Ptr root{cJSON_CreateArray()};
    for (const auto &info : brewlog::store::list()) {
        cJSON *o = cJSON_CreateObject();
        cJSON_AddItemToArray(root.get(), o);
        cJSON_AddNumberToObject(o, "id", info.id);
        cJSON_AddNumberToObject(o, "bytes", info.bytes);
        cJSON_AddNumberToObject(o, "samples", info.samples);
        cJSON_AddNumberToObject(o, "brew_s", info.brew_ms * 1e-3);
        add_time(o, "start_unix", info.start_unix);
    }
    return send_json(req, root.get());
}

esp_err_t send_log_meta(httpd_req_t *req, FILE *file)
{
    const auto header = brewlog::read_header(file);
    const auto meta = header ? brewlog::read_meta(file, *header) : std::nullopt;
    if (!meta) {
        return refuse(req, HTTPD_500, "the log is damaged");
    }
    const json::Ptr root{cJSON_ParseWithLength(meta->data(), meta->size())};
    if (!root) {
        return refuse(req, HTTPD_500, "the log is damaged");
    }
    add_time(root.get(), "start_unix", header->start_unix);
    return send_json(req, root.get());
}

esp_err_t get_log(httpd_req_t *req)
{
    const auto uri = parse_log_uri(req->uri);
    const bool csv = uri && uri->suffix == ".csv";
    const bool meta = uri && uri->suffix == ".json";
    const File file = csv || meta ? brewlog::store::open(uri->id) : nullptr;
    if (!file) {
        return refuse(req, HTTPD_404, "not found");
    }
    if (meta) {
        return send_log_meta(req, file.get());
    }
    CsvResponse response{req};
    return response.finish(brewlog::export_csv(file.get(), response.sink()));
}

esp_err_t delete_log(httpd_req_t *req)
{
    const auto uri = parse_log_uri(req->uri);
    if (!uri || !uri->suffix.empty() || !brewlog::store::remove(uri->id)) {
        return refuse(req, HTTPD_404, "not found");
    }
    return send_ok(req);
}

// The time is relative to the latest sample.
esp_err_t get_idle(httpd_req_t *req)
{
    const brewlog::SampleRing &ring = s_hooks.idle();
    const uint32_t end = ring.end();
    brewlog::Sample sample;
    const uint32_t t0_ms = end > 0 && ring.read(end - 1, sample) ? sample.t_ms : 0;

    CsvResponse response{req};
    brewlog::CsvWriter csv{brewlog::columns(), t0_ms, response.sink()};
    bool ok = true;
    for (uint32_t i = ring.begin(); ok && i < end; i++) {
        // The oldest samples may disappear during the download.
        if (ring.read(i, sample)) {
            ok = csv.row(reinterpret_cast<const std::byte *>(&sample));
        }
    }
    return response.finish(ok && csv.finish());
}

esp_err_t get_fields(httpd_req_t *req)
{
    return send_json(req, brewlog::fields_json().get());
}

// --- raw signals ----------------------------------------------------------------------------

const char *name(adc_channel_t channel)
{
    switch (channel) {
    case board::kAdcEf1:
        return "ef1_v";
    case board::kAdcNtc1:
        return "ntc1_v";
    case board::kAdcVrefHalf:
        return "v24_half_v";
    case board::kAdcPressure:
        return "pressure_v";
    case board::kAdcProbe:
        return "probe_v";
    default:
        return "unknown";
    }
}

// Records for some seconds, then answers. One signal after the other, not sorted by time.
esp_err_t get_raw(httpd_req_t *req)
{
    const raw::Ptr recording = raw::record();
    if (!recording) {
        return refuse(req, HTTPD_500, "not enough memory");
    }
    CsvResponse response{req};
    const brewlog::Sink sink = response.sink();
    std::string text = "t_ms,signal,value\n";
    bool ok = true;
    const auto row = [&](uint32_t t_us, const char *signal, double value, int decimals) {
        char line[64];
        const int n = std::snprintf(line, sizeof(line), "%.3f,%s,%.*f\n", t_us * 1e-3, signal, decimals, value);
        text.append(line, std::min<size_t>(n, sizeof(line) - 1));
        if (ok && text.size() >= kChunkBytes) {
            ok = sink(text);
            text.clear();
        }
    };
    for (size_t i = 0; ok && i < raw::kSignals; i++) {
        const auto &s = recording->signals[i];
        row(0, raw::kSignalNames[i], s.first_level, 0);
        for (uint32_t k = 0; ok && k < s.count; k++) {
            row(s.edges[k] >> 1, raw::kSignalNames[i], s.edges[k] & 1u, 0);
        }
    }
    for (size_t i = 0; ok && i < recording->analog_count; i++) {
        const auto &a = recording->analog[i];
        row(a.t_us, name(a.channel), static_cast<double>(a.volts), 3);
    }
    return response.finish(ok && (text.empty() || sink(text)));
}

// --- firmware -------------------------------------------------------------------------------

// Also false after a short brew during the upload.
bool update_allowed()
{
    return s_hooks.flash_write_allowed() && s_hooks.logs_stored();
}

esp_err_t post_ota(httpd_req_t *req)
{
    if (!s_hooks.logs_stored()) {
        return refuse(req, "409 Conflict",
                      "the log of the last brew is not stored yet, try again in a minute");
    }
    const auto partition = ota::receive(req, update_allowed);
    if (!partition) {
        ESP_LOGE(TAG, "OTA: %s", partition.error().message.c_str());
        return refuse(req, partition.error().status, partition.error().message);
    }
    ESP_LOGI(TAG, "OTA complete, restarting from %s", (*partition)->label);
    send_ok(req);
    vTaskDelay(pdMS_TO_TICKS(kRestartDelayMs));
    esp_restart();
}

// --- web UI ---------------------------------------------------------------------------------

// Only plain names in the root directory, never the brew logs or hidden files.
bool valid_file_name(std::string_view name)
{
    return !name.empty() && name.size() <= 32 && name.front() != '.' &&
           std::ranges::all_of(name, [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '.' || c == '_' || c == '-';
           });
}

const char *content_type(std::string_view name)
{
    if (name.ends_with(".html")) {
        return "text/html; charset=utf-8";
    }
    if (name.ends_with(".js")) {
        return "text/javascript; charset=utf-8";
    }
    if (name.ends_with(".css")) {
        return "text/css; charset=utf-8";
    }
    return "application/octet-stream";
}

esp_err_t get_setup(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_sendstr(req, setup_html);
}

esp_err_t redirect_to_setup(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/setup");
    return httpd_resp_send(req, nullptr, 0);
}

esp_err_t get_file(httpd_req_t *req)
{
    std::string_view name = req->uri;
    name = name.substr(1, name.find('?') - 1);
    const bool index = name.empty();
    if (index) {
        if (wifi::provisioning() && s_settings->ssid.empty()) {
            return redirect_to_setup(req);
        }
        name = "index.html";
    }
    File file;
    if (valid_file_name(name)) {
        file.reset(std::fopen((kWwwRoot + std::string(name)).c_str(), "rb"));
    }
    if (!file) {
        // Without a web UI the device must still be reachable.
        return index ? redirect_to_setup(req) : refuse(req, HTTPD_404, "not found");
    }
    httpd_resp_set_type(req, content_type(name));
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    std::vector<char> chunk(kChunkBytes);
    while (const size_t n = std::fread(chunk.data(), 1, chunk.size(), file.get())) {
        if (httpd_resp_send_chunk(req, chunk.data(), n) != ESP_OK) {
            return ESP_FAIL;
        }
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

// Empty on success, otherwise the error message.
std::string receive_file(httpd_req_t *req, const char *path)
{
    File file{std::fopen(path, "wb")};
    if (!file) {
        return "could not create the file";
    }
    std::vector<char> chunk(kChunkBytes);
    for (size_t remaining = req->content_len; remaining > 0;) {
        const int n = httpd_req_recv(req, chunk.data(), std::min(remaining, chunk.size()));
        if (n <= 0) {
            return "upload interrupted";
        }
        if (!s_hooks.flash_write_allowed()) {
            return "aborted, a brew has started";
        }
        if (std::fwrite(chunk.data(), 1, n, file.get()) != static_cast<size_t>(n)) {
            return "could not write the file";
        }
        remaining -= n;
    }
    // Buffered data may fail only now.
    return std::fclose(file.release()) == 0 ? "" : "could not write the file";
}

esp_err_t put_www(httpd_req_t *req)
{
    const std::string_view name = std::string_view(req->uri).substr(kWwwUri.size());
    if (!valid_file_name(name)) {
        return refuse(req, HTTPD_400, "invalid file name");
    }
    if (req->content_len > kMaxFileBytes) {
        return refuse(req, "413 Content Too Large", "file is too large");
    }
    // Replace the old file only when the new one is complete.
    std::string error = receive_file(req, kUploadPath);
    if (error.empty() &&
        std::rename(kUploadPath, (kWwwRoot + std::string(name)).c_str()) != 0) {
        error = "could not replace the file";
    }
    if (!error.empty()) {
        unlink(kUploadPath);
        return refuse(req, HTTPD_500, error);
    }
    return send_ok(req);
}

struct Route {
    const char *uri;
    httpd_method_t method;
    Handler handler;
    bool websocket = false;
};

// The first match wins.
constexpr Route kRoutes[] = {
    {"/api/status", HTTP_GET, get_status},
    {"/api/diag", HTTP_GET, get_diag},
    {"/api/params", HTTP_GET, get_params},
    {"/api/params", HTTP_PUT, protect<put_params>},
    {"/api/params/schema", HTTP_GET, get_schema},
    {"/api/cal", HTTP_GET, get_cal},
    {"/api/cal/ntc_point", HTTP_POST, authenticate<post_ntc_point>},
    {"/api/cal/ntc_point", HTTP_DELETE, authenticate<delete_ntc_point>},
    {"/api/flowcal/start", HTTP_POST, authenticate<start_flowcal>},
    {"/api/flowcal/stop", HTTP_POST, authenticate<stop_flowcal>},
    {"/api/flowcal/run", HTTP_DELETE, authenticate<delete_flowcal_run>},
    {"/api/net", HTTP_GET, get_net},
    {"/api/net", HTTP_PUT, protect<put_net, true>},
    {"/api/ota", HTTP_POST, protect<post_ota>},
    {"/api/www/*", HTTP_PUT, protect<put_www>},
    {"/api/logs", HTTP_GET, get_logs},
    {"/api/logs/*", HTTP_GET, get_log},
    {"/api/logs/*", HTTP_DELETE, protect<delete_log>},
    {"/api/idle.csv", HTTP_GET, get_idle},
    {"/api/raw.csv", HTTP_GET, get_raw},
    {"/api/fields", HTTP_GET, get_fields},
    {"/ws", HTTP_GET, live::handler, true},
    {"/setup", HTTP_GET, get_setup},
    {"/*", HTTP_GET, get_file},
};

}  // namespace

esp_err_t start(const Hooks &hooks, Settings &settings)
{
    s_hooks = hooks;
    s_settings = &settings;
    s_boot_id = esp_random();

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.core_id = kCore;
    cfg.task_priority = kPriority;
    cfg.stack_size = kStackBytes;
    cfg.max_uri_handlers = std::size(kRoutes);
    cfg.uri_match_fn = httpd_uri_match_wildcard;
    cfg.lru_purge_enable = true;

    httpd_handle_t server = nullptr;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &cfg), TAG, "start");
    for (const Route &r : kRoutes) {
        httpd_uri_t uri = {};
        uri.uri = r.uri;
        uri.method = r.method;
        uri.handler = r.handler;
        uri.is_websocket = r.websocket;
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &uri), TAG, "%s", r.uri);
    }
    return live::start(server, hooks.latest);
}

}  // namespace net::http
