#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "log_file.hpp"
#include "sample_ring.hpp"
#include "trigger.hpp"

// The brew logs in /littlefs/logs. Core 0 only. Functions that write to the flash say so.
namespace brewlog::store {

struct Info {
    uint32_t id = 0;
    uint32_t bytes = 0;
    uint32_t samples = 0;
    uint32_t brew_ms = 0;    // SOL1 on to off
    int64_t start_unix = 0;  // 0 = unknown
};

// Find the existing logs. The file system must be mounted.
void init();

// Newest first
std::vector<Info> list();

// Id of the last log that was written, empty if there is none.
std::optional<uint32_t> newest();

// Null if it does not exist.
File open(uint32_t id);

// False if it does not exist or is in use. Writes to the flash.
bool remove(uint32_t id);

// Writes one recording in small steps, so that the caller can empty its queue in between and stop
// while no flash write is allowed. The file appears under its name only when it is complete.
class Writer {
public:
    enum class Result { More, Done, Failed };

    // Deletes the oldest logs if there is not enough space. Writes to the flash.
    bool begin(const Recording &recording, const SampleRing &ring, std::string_view firmware,
               const config::Params &params);

    // Writes to the flash. After Done or Failed the writer is free again.
    Result step(const SampleRing &ring);

    bool active() const { return file_ != nullptr; }
    uint32_t id() const { return id_; }

private:
    void discard();

    File file_;
    uint32_t id_ = 0;
    uint32_t next_ = 0;
    uint32_t end_ = 0;
};

}  // namespace brewlog::store
