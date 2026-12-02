#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace cvw::bridge {
using Bytes = std::vector<uint8_t>;
struct Packet {
    uint8_t type;
    uint64_t seq;
    Bytes payload;
};
struct Batch {
    struct Record {
        uint32_t tick, id;
        Bytes data;
    };
    uint64_t epoch, first;
    std::vector<Record> records;
};
void append(Bytes& out, uint64_t n, unsigned bytes);
uint64_t read(std::span<const uint8_t> bytes);
uint32_t crc32(std::span<const uint8_t> bytes);
Bytes encode(Packet const& packet);
Bytes encode_rx(Batch const& record);
Batch decode_rx(Packet const& packet);
class Parser {
    Bytes pending;
public:
    bool empty() const { return pending.empty(); }
    unsigned errors = 0;
    std::vector<Packet> feed(std::span<const uint8_t> bytes);
};
std::string hex(std::span<const uint8_t> bytes);
Bytes unhex(std::string const& input, size_t maxBytes);
}
