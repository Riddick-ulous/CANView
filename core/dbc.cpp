#include "dbc.hpp"
#include <Windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <bit>
#include <regex>
#include <set>
#include <sstream>

namespace cvw {
std::string hash_bytes(std::string_view contents) {
    require(contents.size() <= ULONG_MAX,"Text too large");
    std::array<uint8_t,32> hash{};
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,
        reinterpret_cast<PUCHAR>(const_cast<char*>(contents.data())),ULONG(contents.size()),
        hash.data(),ULONG(hash.size()))>=0,"SHA-256 unavailable","InternalError");
    auto result=bridge::hex(hash);
    std::erase(result,' ');
    std::ranges::transform(result,result.begin(),[](unsigned char c){return char(std::tolower(c));});
    return result;
}
std::vector<int> bits(int start,int width,bool motorola,unsigned size) {
    require(start>=0 && width>=1 && width<=64,"Invalid bit field");
    std::vector<int> positions;
    for (int i=0;i<width;++i) {
        require(start>=0 && unsigned(start)<8*size,"Bit field outside payload","InvalidLength");
        positions.push_back(start);
        start=motorola && start%8==0 ? start+15 : start+(motorola ? -1 : 1);
    }
    if (motorola) std::ranges::reverse(positions);
    return positions;
}
void write_bits(bridge::Bytes& data,std::vector<int> const& positions,U value) {
    for (size_t i=0;i<positions.size();++i) {
        auto bit=positions[i];
        auto b=uint8_t(1u<<(bit%8));
        auto& byte=data[bit/8];
        byte=uint8_t((byte & ~b) | ((value>>i)&1 ? b : 0));
    }
}
U read_bits(bridge::Bytes const& data,std::vector<int> const& positions) {
    U n=0;
    for (size_t i=0;i<positions.size();++i) {
        auto bit=positions[i];
        n |= U((data[bit/8]>>(bit%8))&1) << i;
    }
    return n;
}
namespace {
std::string transcode(std::string const& bytes,std::string const& encoding) {
    require(encoding=="cp1252" || encoding=="utf-8","Supported encodings: cp1252, utf-8");
    auto page=encoding=="cp1252" ? 1252u : CP_UTF8;
    auto flags=encoding=="cp1252" ? 0u : MB_ERR_INVALID_CHARS;
    auto n=MultiByteToWideChar(page,flags,bytes.data(),int(bytes.size()),nullptr,0);
    require(n>0,"Invalid DBC encoding","DbcInvalid");
    std::wstring w(n,L'\0');
    MultiByteToWideChar(page,flags,bytes.data(),int(bytes.size()),w.data(),n);
    if (!w.empty() && w[0]==0xfeff) w.erase(0,1);
    return winrt::to_string(w);
}
bool in_limits(Signal const& s,double x) {
    return x>=s.min && x<=s.max;
}
double physical(Signal const& s,U n) {
    if (s.isSigned && s.width<64 && ((n>>(s.width-1))&1)) n |= (~U(0))<<s.width;
    return (s.isSigned ? double(std::bit_cast<int64_t>(n)) : double(n))*s.factor+s.offset;
}
U raw(Signal const& s,double x) {
    require(in_limits(s,x),"Physical input outside DBC limits","OutOfRange");
    double r=std::round((x-s.offset)/s.factor);
    auto max=std::ldexp(1.0,s.width-(s.isSigned ? 1 : 0));
    require(r >= (s.isSigned ? -max : 0) && r < max && in_limits(s,r*s.factor+s.offset),
        "Quantized signal outside representable or declared limits","OutOfRange");
    return s.isSigned ? std::bit_cast<U>(int64_t(r)) : U(r);
}
J json_raw(Signal const& s,U n) {
    if (s.isSigned && s.width<64 && ((n>>(s.width-1))&1)) n|=(~U(0))<<s.width;
    if (s.isSigned) {
        auto x=std::bit_cast<int64_t>(n);
        if (x>=-9007199254740991LL && x<=9007199254740991LL) return val(x);
        return obj({{"type",val("int64")},{"value",val(std::to_string(x))}});
    }
    if (n<=9007199254740991ULL) return val(n);
    return obj({{"type",val("uint64")},{"value",dec(n)}});
}
bool active(Signal const& s,std::optional<U> mux) {
    return s.mux.empty() || s.mux=="M" || (mux && *mux==std::stoull(s.mux.substr(1)));
}
}
Dbc import_dbc(std::string bytes,std::string name,std::string encoding) {
    require(!bytes.empty() && bytes.size()<=1000000,"DBC size outside import bounds");
    Dbc dbc{hash_bytes(bytes),std::move(bytes),std::move(name),std::move(encoding),{}};
    static const std::regex bo(R"(^\s*BO_\s+(\d+)\s+([A-Za-z0-9_]+)\s*:\s*(\d+)\s+\S+.*$)");
    static const std::regex sg(R"rx(^\s*SG_\s+([A-Za-z0-9_]+)\s*(M|m\d+)?\s*:\s*(\d+)\|(\d+)@([01])([+-])\s*\(([^,]+),([^)]+)\)\s*\[([^|]+)\|([^\]]+)\]\s*"([^"]*)".*$)rx");
    static const std::regex choices(R"(^\s*VAL_\s+(\d+)\s+(\w+)\s+(.+)\s*;\s*$)");
    static const std::regex label(R"rx((-?\d+)\s+"([^"]*)")rx");
    static const std::regex format(R"rx(^\s*BA_\s+"VFrameFormat"\s+BO_\s+(\d+)\s+(\d+)\s*;\s*$)rx");
    std::map<U,size_t> byRawId;
    std::istringstream lines(transcode(dbc.text,dbc.encoding));
    size_t index=0;
    for (std::string line;std::getline(lines,line);) {
        ++index;
        require(line.size()<=4096,"DBC line exceeds supported length","DbcInvalid");
        if (!line.empty() && line.back()=='\r') line.pop_back();
        std::smatch m;
        size_t first=line.find_first_not_of(" \t");
        auto text=first==line.npos ? std::string_view{} : std::string_view(line).substr(first);
        try {
            if (std::regex_match(line,m,bo)) {
                U id=std::stoull(m[1]);
                U length=std::stoull(m[3]);
                bool ext=(id&0x80000000)!=0;
                require((id&~(ext ? 0x9fffffffULL : 0x7ffULL))==0 && length<=64,"Invalid ID or length","DbcInvalid");
                require(byRawId.emplace(id,dbc.messages.size()).second,"Duplicate message ID within DBC","DbcCollision");
                dbc.messages.push_back({unsigned(id&0x1fffffff),unsigned(length),ext,false,m[2],{}});
            } else if (std::regex_match(line,m,sg)) {
                require(!dbc.messages.empty(),"Signal without message","DbcInvalid");
                auto& msg=dbc.messages.back();
                auto real=[](std::string const& text) {
                    size_t consumed=0;
                    auto x=std::stod(text,&consumed);
                    require(std::isfinite(x) && text.find_first_not_of(" \t",consumed)==text.npos,
                        "Invalid numeric literal","DbcInvalid");
                    return x;
                };
                Signal s{m[1],m[11],m[2],std::stoi(m[3]),std::stoi(m[4]),m[5]=="0",m[6]=="-",
                    real(m[7]),real(m[8]),real(m[9]),real(m[10]),{}};
                require(s.factor!=0 && s.min<=s.max,"Invalid scale or limits","DbcInvalid");
                auto positions=bits(s.start,s.width,s.motorola,msg.length);
                for (auto const& prev:msg.signals) {
                    require(s.name!=prev.name,"Duplicate DBC signal","DbcInvalid");
                    if (s.mux.starts_with("m") && prev.mux.starts_with("m") &&
                        std::stoull(s.mux.substr(1))!=std::stoull(prev.mux.substr(1))) continue;
                    for (auto bit:bits(prev.start,prev.width,prev.motorola,msg.length))
                        require(std::ranges::find(positions,bit)==positions.end(),"Overlapping DBC signals","Overlap");
                }
                msg.signals.push_back(std::move(s));
            } else if (std::regex_match(line,m,choices)) {
                auto& msg=dbc.messages.at(byRawId.at(std::stoull(m[1])));
                auto signal=std::ranges::find_if(msg.signals,[&](auto const& s){return s.name==m[2];});
                require(signal!=msg.signals.end(),"Unknown choice signal","DbcInvalid");
                auto values=m[3].str();
                for (std::sregex_iterator it(values.begin(),values.end(),label),end;it!=end;++it)
                    signal->choices.emplace(std::stoll((*it)[1]),(*it)[2]);
            } else if (std::regex_match(line,m,format)) {
                auto fmt=std::stoi(m[2]);
                require(fmt==0 || fmt==1 || fmt==14 || fmt==15,"Unsupported VFrameFormat","UnsupportedCapability");
                auto& msg=dbc.messages.at(byRawId.at(std::stoull(m[1])));
                require(msg.extended==(fmt==1||fmt==15),"Conflicting ID format","DbcInvalid");
                msg.fd=fmt>=14;
            } else {
                require(!text.starts_with("BO_ ") && !text.starts_with("SG_ "),"Malformed message or signal","DbcInvalid");
                require(!text.starts_with("SIG_VALTYPE_ ") && !text.starts_with("SG_MUL_VAL_ "),
                    "Floating-point signals or extended multiplexing are unsupported","UnsupportedCapability");
            }
        } catch (Error const& e) {
            throw Error(e.code,e.what(),obj({{"line",val(index)}}));
        } catch (std::exception const&) {
            throw Error("DbcInvalid","Malformed DBC declaration",obj({{"line",val(index)}}));
        }
    }
    require(!dbc.messages.empty(),"DBC has no messages","DbcInvalid");
    for (auto const& msg:dbc.messages) {
        constexpr std::array lengths{0u,1u,2u,3u,4u,5u,6u,7u,8u,12u,16u,20u,24u,32u,48u,64u};
        require(msg.fd ? std::ranges::find(lengths,msg.length)!=lengths.end() : msg.length<=8,
            "Payload length does not match CAN format","InvalidLength");
        const Signal* selector=nullptr;
        for (auto const& s:msg.signals) if (s.mux=="M") {
            require(!selector && !s.isSigned,"Multiple or signed multiplex selectors","DbcInvalid");
            selector=&s;
        }
        for (auto const& s:msg.signals) if (s.mux.starts_with("m")) {
            auto branch=std::stoull(s.mux.substr(1));
            require(selector && (selector->width==64 || branch < (1ULL<<selector->width)),
                "Unreachable multiplex branch","DbcInvalid");
        }
    }
    return dbc;
}
O decode(Message const& msg,bridge::Bytes const& data) {
    if (msg.length!=data.size()) return obj({{"quality",val("invalidLength")},{"signals",obj()}});
    std::optional<U> mux;
    for (auto const& s:msg.signals) if (s.mux=="M") mux=read_bits(data,bits(s.start,s.width,s.motorola,msg.length));
    bool listed=false,branches=false;
    for (auto const& s:msg.signals) if (s.mux.starts_with("m")) {
        branches=true;
        listed|=active(s,mux);
    }
    if (branches && !listed) return obj({{"quality",val("invalidMux")},{"signals",obj()}});
    O out;
    bool range=true;
    for (auto const& s:msg.signals) if (active(s,mux)) {
        auto n=read_bits(data,bits(s.start,s.width,s.motorola,msg.length));
        auto x=physical(s,n);
        if (!std::isfinite(x)) return obj({{"quality",val("decodeError")},{"signals",obj()}});
        auto q=in_limits(s,x);
        range &= q;
        auto rawValue=json_raw(s,n);
        auto result=obj({{"raw",rawValue},{"value",val(x)},{"unit",val(s.unit)},{"quality",val(q?"valid":"outOfRange")}});
        if (rawValue.ValueType()==JsonValueType::Number) {
            auto choice=s.choices.find(int64_t(rawValue.GetNumber()));
            if (choice!=s.choices.end()) put(result,"choice",val(choice->second));
        }
        put(out,s.name,result);
    }
    return obj({{"quality",val(range?"valid":"outOfRange")},{"signals",out},{"message",val(msg.name)}});
}
bridge::Bytes encode(Message const& msg,O const& values) {
    bridge::Bytes result(msg.length);
    std::optional<U> mux;
    for (auto const& s:msg.signals) if (s.mux=="M") {
        require(has(values,s.name),"Missing multiplex selector");
        mux=raw(s,num(values,s.name));
    }
    size_t count=0;
    bool listed=false,branches=false;
    for (auto const& s:msg.signals) {
        if (s.mux.starts_with("m")) { branches=true; listed|=active(s,mux); }
        if (!active(s,mux)) continue;
        require(has(values,s.name),"Missing active DBC signal");
        write_bits(result,bits(s.start,s.width,s.motorola,msg.length),raw(s,num(values,s.name)));
        ++count;
    }
    require(!branches || listed,"Unknown multiplex branch");
    require(count==values.Size(),"Unexpected or inactive DBC signal");
    return result;
}
}
