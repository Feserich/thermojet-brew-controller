#include "params.hpp"

#include <algorithm>
#include <cstring>

namespace config {

namespace {

constexpr uint32_t kMagic = 0x43474153;  // "SAGC"
constexpr uint16_t kFormatVersion = 1;   // of the blob layout, not of the parameter set

struct Header {
    uint32_t magic;
    uint16_t version;
    uint16_t count;
    uint32_t crc;  // over all entries
};
static_assert(sizeof(Header) == kBlobHeaderBytes);

struct Entry {
    uint32_t key;
    float value;
};
static_assert(sizeof(Entry) == kBlobEntryBytes);

// FNV-1a over "group.name"
uint32_t key(const Field &f)
{
    uint32_t hash = 2166136261u;
    const auto add = [&hash](std::string_view s) {
        for (const char c : s) {
            hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
        }
    };
    add(f.group);
    add(".");
    add(f.name);
    return hash;
}

uint32_t crc32(std::span<const std::byte> data)
{
    uint32_t crc = ~0u;
    for (const std::byte b : data) {
        crc ^= std::to_integer<uint32_t>(b);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
        }
    }
    return ~crc;
}

}  // namespace

size_t blob_size()
{
    return sizeof(Header) + fields().size() * sizeof(Entry);
}

size_t encode(const Params &p, std::span<std::byte> out)
{
    if (out.size() < blob_size()) {
        return 0;
    }
    const auto entries = out.subspan(sizeof(Header), fields().size() * sizeof(Entry));
    size_t offset = 0;
    for (const Field &f : fields()) {
        const Entry e{key(f), p.*f.member};
        std::memcpy(&entries[offset], &e, sizeof(e));
        offset += sizeof(e);
    }
    const Header h{kMagic, kFormatVersion, static_cast<uint16_t>(fields().size()), crc32(entries)};
    std::memcpy(out.data(), &h, sizeof(h));
    return blob_size();
}

std::optional<Params> decode(std::span<const std::byte> blob)
{
    Header h;
    if (blob.size() < sizeof(h)) {
        return std::nullopt;
    }
    std::memcpy(&h, blob.data(), sizeof(h));
    const auto entries = blob.subspan(sizeof(h));
    if (h.magic != kMagic || h.version != kFormatVersion ||
        entries.size() != h.count * sizeof(Entry) || h.crc != crc32(entries)) {
        return std::nullopt;
    }

    Params p;
    for (size_t offset = 0; offset < entries.size(); offset += sizeof(Entry)) {
        Entry e;
        std::memcpy(&e, &entries[offset], sizeof(e));
        const auto it =
            std::ranges::find_if(fields(), [&](const Field &f) { return key(f) == e.key; });
        if (it != fields().end() && it->accepts(e.value)) {
            p.*it->member = e.value;
        }
    }
    return p;
}

}  // namespace config
