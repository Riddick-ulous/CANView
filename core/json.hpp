#pragma once
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <charconv>
#include <climits>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace cvw {
using namespace winrt::Windows::Data::Json;
using J = IJsonValue;
using O = JsonObject;
using A = JsonArray;
using U = uint64_t;
struct Error : std::runtime_error {
    std::string code;
    O details;
    Error(std::string c, std::string m, O d = {}) : std::runtime_error(m), code(std::move(c)), details(std::move(d)) {}
};
inline void require(bool test, const char* message, const char* code = "InvalidArgument") {
    if (!test) throw Error(code, message);
}
inline auto wide(std::string_view s) { return winrt::to_hstring(s); }
inline auto narrow(winrt::hstring const& s) { return winrt::to_string(s); }
inline J val(J const& x) { return x; }
inline J val(const char* x) { return JsonValue::CreateStringValue(wide(x)); }
inline J val(std::string_view x) { return JsonValue::CreateStringValue(wide(x)); }
inline J val(std::string const& x) { return val(std::string_view(x)); }
inline J val(bool x) { return JsonValue::CreateBooleanValue(x); }
template<class N> requires(std::is_arithmetic_v<N> && !std::is_same_v<N, bool>)
J val(N x) { return JsonValue::CreateNumberValue(static_cast<double>(x)); }
inline J nil() { return JsonValue::CreateNullValue(); }
inline J dec(U x) { return val(std::to_string(x)); }
inline O obj(std::initializer_list<std::pair<std::string_view, J>> fields = {}) {
    O o;
    for (auto const& [k,v] : fields) o.Insert(wide(k),v);
    return o;
}
inline A arr(std::initializer_list<J> items = {}) {
    A a;
    for (auto const& x : items) a.Append(x);
    return a;
}
inline J get(O const& o, std::string_view k) {
    auto h = wide(k);
    return o.HasKey(h) ? o.Lookup(h) : nil();
}
inline bool has(O const& o, std::string_view k) { return o.HasKey(wide(k)); }
inline void put(O const& o, std::string_view k, J const& x) { o.Insert(wide(k),x); }
inline std::string str(O const& o, std::string_view k, std::string_view fallback = "") {
    return has(o,k) ? narrow(get(o,k).GetString()) : std::string(fallback);
}
inline double num(O const& o, std::string_view k, double fallback = 0) {
    auto n = has(o,k) ? get(o,k).GetNumber() : fallback;
    require(std::isfinite(n), "Expected finite number");
    return n;
}
inline int integer(O const& o, std::string_view k, int fallback = 0) {
    auto n = num(o,k,fallback);
    require(n == std::trunc(n) && n >= INT_MIN && n <= INT_MAX, "Expected integer");
    return static_cast<int>(n);
}
inline bool boolean(O const& o, std::string_view k, bool fallback = false) {
    return has(o,k) ? get(o,k).GetBoolean() : fallback;
}
inline U uint_string(O const& o, std::string_view k, U fallback = 0) {
    if (!has(o,k)) return fallback;
    auto s = str(o,k);
    U n = 0;
    auto [p,e] = std::from_chars(s.data(),s.data()+s.size(),n);
    require(p == s.data()+s.size() && e == std::errc{}, "Expected unsigned decimal string");
    return n;
}
inline O object(O const& o, std::string_view k) { return has(o,k) ? get(o,k).GetObject() : O{}; }
inline A array(O const& o, std::string_view k) { return has(o,k) ? get(o,k).GetArray() : A{}; }
inline O parse(std::string_view s) {
    O result{nullptr};
    require(O::TryParse(wide(s),result), "Malformed JSON object");
    return result;
}
inline std::string dump(J const& x) { return narrow(x.Stringify()); }
inline std::string signature(J const& x) {
    if (x.ValueType()==JsonValueType::Object) {
        std::map<std::string,J> entries;
        for (auto const& entry:x.GetObject()) entries.emplace(narrow(entry.Key()),entry.Value());
        std::string out="{";
        for (auto const& [key,value]:entries) {
            if (out.size()>1) out+=',';
            out+=dump(val(key))+":"+signature(value);
        }
        return out+"}";
    }
    if (x.ValueType()==JsonValueType::Array) {
        std::string out="[";
        for (auto const& value:x.GetArray()) {
            if (out.size()>1) out+=',';
            out+=signature(value);
        }
        return out+"]";
    }
    return dump(x);
}
}
