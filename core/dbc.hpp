#pragma once
#include "bridge.hpp"
#include "json.hpp"
#include <map>
#include <optional>

namespace cvw {
struct Signal {
    std::string name, unit, mux;
    int start, width;
    bool motorola, isSigned;
    double factor, offset, min, max;
    std::map<int64_t,std::string> choices;
};
struct Message {
    unsigned id, length;
    bool extended, fd;
    std::string name;
    std::vector<Signal> signals;
};
struct Dbc {
    std::string hash, text, name, encoding;
    std::vector<Message> messages;
};
std::string hash_bytes(std::string_view contents);
std::vector<int> bits(int start,int width,bool motorola,unsigned payloadBytes);
void write_bits(bridge::Bytes& data,std::vector<int> const& positions,U value);
U read_bits(bridge::Bytes const& data,std::vector<int> const& positions);
Dbc import_dbc(std::string bytes,std::string name,std::string encoding);
O decode(Message const& message,bridge::Bytes const& data);
bridge::Bytes encode(Message const& message,O const& values);
}
