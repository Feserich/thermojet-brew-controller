#include "http.hpp"

#include <algorithm>
#include <cstdio>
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

#include "ota.hpp"
#include "params_json.hpp"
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

constinit Hooks s_hooks{};
constinit Settings *s_settings = nullptr;
constinit uint32_t s_boot_id = 0;  // random, tells clients that the device has restarted

struct FileCloser {
    void operator()(FILE *f) const { std::fclose(f); }
};
using File = std::unique_ptr<FILE, FileCloser>;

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

// For every request that changes something. All of them write to the flash.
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

// --- network settings -----------------------------------------------------------------------

esp_err_t get_net(httpd_req_t *req)
{
    const json::Ptr root{cJSON_CreateObject()};
    cJSON_AddStringToObject(root.get(), "hostname", s_settings->hostname.c_str());
    cJSON_AddStringToObject(root.get(), "ssid", s_settings->ssid.c_str());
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
    wifi::apply(*s);  // after the answer: this may end the connection
    return err;
}

// --- firmware -------------------------------------------------------------------------------

esp_err_t post_ota(httpd_req_t *req)
{
    const auto partition = ota::receive(req, s_hooks.flash_write_allowed);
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
};

// The first match wins.
constexpr Route kRoutes[] = {
    {"/api/status", HTTP_GET, get_status},
    {"/api/diag", HTTP_GET, get_diag},
    {"/api/params", HTTP_GET, get_params},
    {"/api/params", HTTP_PUT, protect<put_params>},
    {"/api/params/schema", HTTP_GET, get_schema},
    {"/api/net", HTTP_GET, get_net},
    {"/api/net", HTTP_PUT, protect<put_net, true>},
    {"/api/ota", HTTP_POST, protect<post_ota>},
    {"/api/www/*", HTTP_PUT, protect<put_www>},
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
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &uri), TAG, "%s", r.uri);
    }
    return ESP_OK;
}

}  // namespace net::http
