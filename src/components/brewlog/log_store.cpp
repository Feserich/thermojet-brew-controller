#include "log_store.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <ctime>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs_handle.hpp"

#include "clock.hpp"

namespace brewlog::store {

namespace {

constexpr char TAG[] = "brewlog";
constexpr char kPartition[] = "littlefs";
constexpr char kDirectory[] = "/littlefs/logs";
constexpr char kTemporary[] = "/littlefs/logs/.new";
constexpr std::string_view kSuffix = ".log";
constexpr size_t kMaxFillPercent = 80;
constexpr size_t kChunkSamples = 32;
constexpr size_t kOverheadBytes = 8192;  // header, meta data and partly filled blocks

constexpr char kNamespace[] = "brewlog";
constexpr char kNextId[] = "next_id";

constinit uint32_t s_next_id = 1;             // only used by init() and the writer
constinit std::atomic<uint32_t> s_newest{0};  // 0 = none

std::string path(uint32_t id)
{
    char name[16];
    std::snprintf(name, sizeof(name), "/%05u", static_cast<unsigned>(id));
    return std::string(kDirectory) + name + std::string(kSuffix);
}

std::optional<uint32_t> parse(std::string_view name)
{
    uint32_t id = 0;
    const char *end = name.data() + name.size();
    const auto [rest, error] = std::from_chars(name.data(), end, id);
    if (error != std::errc{} || std::string_view(rest, end) != kSuffix) {
        return std::nullopt;
    }
    return id;
}

// Oldest first
std::vector<uint32_t> ids()
{
    std::vector<uint32_t> result;
    DIR *directory = opendir(kDirectory);
    if (!directory) {
        return result;  // it is created with the first log
    }
    while (const dirent *entry = readdir(directory)) {
        if (const auto id = parse(entry->d_name)) {
            result.push_back(*id);
        }
    }
    closedir(directory);
    std::ranges::sort(result);
    return result;
}

// The ids go on after logs were deleted, even if that was all of them. Downloaded files therefore
// never get the same name twice.
uint32_t load_next_id()
{
    uint32_t id = 1;
    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READONLY, &err);
    if (err == ESP_OK) {
        nvs->get_item(kNextId, id);
    }
    return id;
}

void save_next_id(uint32_t id)
{
    esp_err_t err;
    const auto nvs = nvs::open_nvs_handle(kNamespace, NVS_READWRITE, &err);
    if (err == ESP_OK) {
        err = nvs->set_item(kNextId, id);
    }
    if (err == ESP_OK) {
        err = nvs->commit();
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "could not store the next id: %s", esp_err_to_name(err));
    }
}

void make_space(size_t bytes)
{
    for (const uint32_t id : ids()) {
        size_t total = 0, used = 0;
        if (esp_littlefs_info(kPartition, &total, &used) != ESP_OK ||
            used + bytes <= total / 100 * kMaxFillPercent) {
            return;
        }
        if (remove(id)) {
            ESP_LOGI(TAG, "deleted log %u to make space", static_cast<unsigned>(id));
        }
    }
}

}  // namespace

void init()
{
    const auto existing = ids();
    const uint32_t newest = existing.empty() ? 0 : existing.back();
    s_newest = newest;
    s_next_id = std::max(newest + 1, load_next_id());
}

std::vector<Info> list()
{
    std::vector<Info> result;
    for (const uint32_t id : ids()) {
        Info info{.id = id};
        const File file = open(id);
        const auto header = file ? read_header(file.get()) : std::nullopt;
        if (header) {
            info.bytes = sizeof(*header) + header->meta_bytes +
                         header->samples * header->sample_bytes;
            info.samples = header->samples;
            info.brew_ms = header->stop_ms - header->start_ms;
            info.start_unix = header->start_unix;
        }
        result.push_back(info);  // a damaged one as well, so that it can be deleted
    }
    std::ranges::reverse(result);
    return result;
}

std::optional<uint32_t> newest()
{
    const uint32_t id = s_newest;
    return id != 0 ? std::optional(id) : std::nullopt;
}

File open(uint32_t id)
{
    return File{std::fopen(path(id).c_str(), "rb")};
}

bool remove(uint32_t id)
{
    return unlink(path(id).c_str()) == 0;
}

bool Writer::begin(const Recording &recording, const SampleRing &ring, std::string_view firmware,
                   const config::Params &params)
{
    next_ = std::max(recording.first, ring.begin());
    end_ = recording.end;
    if (next_ >= end_) {
        ESP_LOGE(TAG, "the brew was overwritten before it could be stored");
        return false;
    }
    if (next_ != recording.first) {
        ESP_LOGW(TAG, "the start of the brew was overwritten");
    }
    make_space((end_ - next_) * sizeof(Sample) + kOverheadBytes);

    if (mkdir(kDirectory, 0775) != 0 && errno != EEXIST) {
        ESP_LOGE(TAG, "could not create %s", kDirectory);
        return false;
    }
    id_ = s_next_id++;
    save_next_id(s_next_id);

    FileHeader header;
    header.samples = end_ - next_;
    header.start_ms = recording.start_ms;
    header.stop_ms = recording.stop_ms;
    // Only now: the clock may have been set during the brew.
    header.start_unix = unix_time_of(recording.start_ms, std::time(nullptr),
                                     static_cast<uint32_t>(esp_timer_get_time() / 1000));
    file_.reset(std::fopen(kTemporary, "wb"));
    if (!file_ || !write_header(file_.get(), header, meta_json(firmware, params))) {
        ESP_LOGE(TAG, "could not write log %u", static_cast<unsigned>(id_));
        discard();
        return false;
    }
    return true;
}

Writer::Result Writer::step(const SampleRing &ring)
{
    std::vector<Sample> chunk(std::min<size_t>(kChunkSamples, end_ - next_));
    for (Sample &s : chunk) {
        if (!ring.read(next_++, s)) {
            ESP_LOGE(TAG, "log %u: samples overwritten", static_cast<unsigned>(id_));
            discard();
            return Result::Failed;
        }
    }
    bool ok = std::fwrite(chunk.data(), sizeof(Sample), chunk.size(), file_.get()) == chunk.size();
    if (ok && next_ < end_) {
        return Result::More;
    }
    // Buffered data may fail only now.
    ok = std::fclose(file_.release()) == 0 && ok;
    if (!ok || std::rename(kTemporary, path(id_).c_str()) != 0) {
        ESP_LOGE(TAG, "could not write log %u", static_cast<unsigned>(id_));
        discard();
        return Result::Failed;
    }
    s_newest = id_;
    return Result::Done;
}

void Writer::discard()
{
    file_.reset();
    unlink(kTemporary);
}

}  // namespace brewlog::store
