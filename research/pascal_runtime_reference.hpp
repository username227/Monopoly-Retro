#pragma once
// Independently written portable examples of generic Pascal runtime semantics.
// Not a drop-in Borland runtime and not an implementation of any game.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace pascal_reference {

inline uint32_t advance(uint32_t& state) noexcept {
    state = state * uint32_t{0x08088405} + uint32_t{1};
    return state;
}
inline uint16_t bounded(uint32_t& state, uint16_t bound) noexcept {
    return static_cast<uint16_t>((uint64_t{advance(state)} * bound) >> 32);
}
inline uint32_t time_seed(uint16_t cx, uint16_t dx) noexcept {
    return uint32_t{cx} | (uint32_t{dx} << 16);
}

constexpr size_t max_short_string = 255;
inline std::string assign(std::string_view src, size_t capacity) {
    return std::string(src.substr(0, std::min(capacity, max_short_string)));
}
inline std::string copy(std::string_view src, int16_t index, int16_t count) {
    src = src.substr(0, max_short_string);
    const auto offset = size_t(std::max<int>(index, 1) - 1);
    return offset >= src.size() || count <= 0 ? std::string{} :
        std::string(src.substr(offset, size_t(count)));
}
inline std::string concat(std::string_view left, std::string_view right) {
    std::string result = assign(left, max_short_string);
    result.append(right.substr(0, max_short_string - result.size()));
    return result;
}
inline std::string insert(std::string_view src, std::string_view dst, int16_t index, size_t capacity) {
    auto result = concat(copy(dst, 1, static_cast<int16_t>(std::max<int>(index, 1) - 1)), src);
    result = concat(result, copy(dst, index, 255));
    return assign(result, capacity);
}
inline std::string erase(std::string_view src, int16_t index, int16_t count) {
    if (count <= 0 || index <= 0 || index > 255) return assign(src, max_short_string);
    return concat(copy(src, 1, int16_t(index-1)),
                  copy(src, int16_t(index+std::min<int>(count,255)),255));
}
inline size_t pos(std::string_view needle, std::string_view haystack) noexcept {
    if (needle.empty()) return 0;
    auto where = haystack.find(needle);
    return where == std::string_view::npos ? 0 : where+1;
}
inline uint8_t upcase(uint8_t ch) noexcept {
    return ch >= 0x61 && ch <= 0x7a ? uint8_t(ch-0x20) : ch;
}

using Real48 = std::array<uint8_t,6>;
inline uint64_t fraction(const Real48& bytes) noexcept {
    uint64_t f = 0;
    for (unsigned i=1;i<=5;++i)
        f |= uint64_t(bytes[i] & (i==5 ? 0x7f : 0xff)) << (8*(i-1));
    return f;
}
inline double decode(const Real48& bytes) noexcept {
    if (!bytes[0]) return 0.0;
    double v = std::ldexp(1.0 + std::ldexp(double(fraction(bytes)),-39),
                          int(bytes[0])-129);
    return (bytes[5]&0x80) ? -v : v;
}
// Exact mathematical encoding of signed int32, not a host-double approximation.
inline Real48 from_int(int32_t n) noexcept {
    Real48 r{};
    if (!n) return r;
    const uint64_t magnitude = n < 0 ? uint64_t(-int64_t(n)) : uint64_t(n);
    unsigned e = 0;
    for (uint64_t q=magnitude; q>1; q>>=1) ++e;
    r[0] = uint8_t(129+e);
    const uint64_t f = (magnitude << (39-e)) - (uint64_t{1}<<39);
    for (unsigned i=1;i<=5;++i) r[i]=uint8_t(f>>(8*(i-1)));
    if(n<0) r[5]|=0x80;
    return r;
}
// Mathematical reference for Trunc / Round (half away from zero).
// Does not model the 16-bit register or flag side effects.
inline std::optional<int32_t> to_int(const Real48& bytes, bool round) noexcept {
    if (!bytes[0]) return int32_t{0};
    const double x = decode(bytes);
    const double y = round ? std::round(x) : std::trunc(x);
    if (y < std::numeric_limits<int32_t>::min() ||
        y > std::numeric_limits<int32_t>::max()) return std::nullopt;
    return static_cast<int32_t>(y);
}
} // namespace pascal_reference
