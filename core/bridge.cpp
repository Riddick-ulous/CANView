#include "bridge.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <stdexcept>

namespace cvw::bridge {
namespace {
constexpr std::array<uint8_t,4> magic{'C','A','N','B'};
constexpr size_t header = 20;
constexpr size_t maxPayload = 4096;
}

void append(Bytes& out, uint64_t n, unsigned bytes) {
    for (unsigned i=0; i<bytes; ++i) out.push_back(static_cast<uint8_t>(n >> (8*i)));
}
uint64_t read(std::span<const uint8_t> bytes) {
    uint64_t n=0;
    for (size_t i=0; i<bytes.size(); ++i) n |= uint64_t(bytes[i]) << (8*i);
    return n;
}
uint32_t crc32(std::span<const uint8_t> bytes) {
    uint32_t crc = 0xffffffff;
    for (auto b : bytes) {
        crc ^= b;
        for (int i=0; i<8; ++i) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
Bytes encode(Packet const& p) {
    if (p.payload.size() > maxPayload) throw std::invalid_argument("Bridge payload exceeds limit");
    Bytes out(magic.begin(),magic.end());
    append(out,1,1);
    append(out,p.type,1);
    append(out,0,2);
    append(out,p.payload.size(),4);
    append(out,p.seq,8);
    out.insert(out.end(),p.payload.begin(),p.payload.end());
    append(out,crc32(out),4);
    return out;
}
Bytes encode_rx(Batch const& rx) {
    if (rx.records.empty() || rx.records.size()>32) throw std::invalid_argument("RX batch count outside v1 bounds");
    Bytes out;
    append(out,0,2); // can0
    append(out,rx.records.size(),2);
    append(out,rx.epoch,8);
    append(out,rx.first,8);
    for (auto const& record:rx.records) {
        if (record.data.size()>8 || record.id>0x7ff) throw std::invalid_argument("Unsupported virtual DICV3 frame");
        append(out,record.tick,4);
        append(out,record.id,4);
        append(out,record.data.size(),1);
        append(out,0,3);
        out.insert(out.end(),record.data.begin(),record.data.end());
        out.resize(out.size()+8-record.data.size());
    }
    return out;
}
Batch decode_rx(Packet const& p) {
    auto b = std::span(p.payload);
    if (p.type!=2 || b.size()<20 || read(b.first(2))!=0)
        throw std::invalid_argument("Invalid virtual RX batch");
    auto count=read(b.subspan(2,2));
    auto first=read(b.subspan(12,8));
    if (count==0 || count>32 || b.size()!=20+20*count || first==0 || first>UINT64_MAX-count)
        throw std::invalid_argument("Invalid RX batch dimensions or sequence");
    Batch batch{read(b.subspan(4,8)),first,{}};
    for (size_t i=0;i<count;++i) {
        auto record=b.subspan(20+20*i,20);
        auto id=read(record.subspan(4,4));
        if (record[8]>8 || read(record.subspan(9,3)) || id>0x7ff)
            throw std::invalid_argument("Invalid virtual RX record");
        batch.records.push_back({uint32_t(read(record.first(4))),uint32_t(id),
            Bytes(record.begin()+12,record.begin()+12+record[8])});
    }
    return batch;
}
std::vector<Packet> Parser::feed(std::span<const uint8_t> bytes) {
    pending.insert(pending.end(),bytes.begin(),bytes.end());
    std::vector<Packet> result;
    size_t cursor=0;
    while (pending.size()-cursor >= magic.size()) {
        auto first=pending.begin()+cursor;
        auto found=std::search(first,pending.end(),magic.begin(),magic.end());
        if (found!=first) {
            ++errors;
            if (found==pending.end()) {
                size_t keep=magic.size()-1;
                while (keep && !std::equal(magic.begin(),magic.begin()+keep,pending.end()-keep)) --keep;
                cursor=pending.size()-keep;
                break;
            }
            cursor=size_t(found-pending.begin());
        }
        auto b=std::span(pending).subspan(cursor);
        if (b.size()<header) break;
        auto n=read(b.subspan(8,4));
        if (b[4]!=1 || b[5]<1 || b[5]>4 || read(b.subspan(6,2)) || n>maxPayload) {
            ++errors;
            ++cursor;
            continue;
        }
        auto end=header+size_t(n);
        if (b.size()<end+4) break;
        if (crc32(b.first(end))!=read(b.subspan(end,4))) {
            ++errors;
            ++cursor;
            continue;
        }
        result.push_back({b[5],read(b.subspan(12,8)),Bytes(b.begin()+header,b.begin()+end)});
        cursor+=end+4;
    }
    pending.erase(pending.begin(),pending.begin()+cursor);
    return result;
}
std::string hex(std::span<const uint8_t> bytes) {
    constexpr char digits[]="0123456789ABCDEF";
    std::string s;
    for (auto b:bytes) {
        if (!s.empty()) s+=' ';
        s+=digits[b>>4];
        s+=digits[b&15];
    }
    return s;
}
Bytes unhex(std::string const& input, size_t maxBytes) {
    Bytes out;
    int high=-1;
    for (unsigned char c:input) {
        if (std::isspace(c)) {
            if (high>=0) throw std::invalid_argument("Whitespace within byte");
            continue;
        }
        int n=(c>='0'&&c<='9') ? c-'0' : (std::tolower(c)-'a'+10);
        if (!std::isxdigit(c) || n<0 || n>15) throw std::invalid_argument("Invalid hex byte");
        if (high<0) high=n;
        else {
            if (out.size()==maxBytes) throw std::invalid_argument("Payload too long");
            out.push_back(uint8_t(16*high+n));
            high=-1;
        }
    }
    if (high>=0) throw std::invalid_argument("Incomplete byte");
    return out;
}
}
