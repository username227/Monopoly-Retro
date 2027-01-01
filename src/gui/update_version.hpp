#pragma once

#include <array>
#include <charconv>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace retro::update {
struct Version {
    std::array<unsigned,3> numbers{};
    bool stable{true};
    unsigned beta{};
    auto operator<=>(const Version&) const = default;
};

inline std::optional<Version> parse_version(std::string_view s) {
    if(s.starts_with('v')) s.remove_prefix(1);
    Version v;
    const auto number=[&](unsigned& n) {
        const auto end=s.find_first_not_of("0123456789");
        const auto part=s.substr(0,end);
        if(part.empty()||(part.size()>1&&part.front()=='0')) return false;
        const auto r=std::from_chars(part.data(),part.data()+part.size(),n);
        if(r.ec!=std::errc{}) return false;
        s.remove_prefix(part.size());return true;
    };
    for(std::size_t i=0;i<v.numbers.size();++i) {
        if(!number(v.numbers[i])) return {};
        if(i+1<v.numbers.size()) {if(!s.starts_with('.')) return {};s.remove_prefix(1);}
    }
    if(s.empty()) return v;
    if(!s.starts_with("-beta")) return {};
    s.remove_prefix(5);v.stable=false;
    if(s.empty()) return v;
    if(!s.starts_with('.')) return {};
    s.remove_prefix(1);
    if(!number(v.beta)||v.beta==0||!s.empty()) return {};
    return v;
}
inline bool eligible(Version current,Version candidate) {
    return candidate>current&&(!current.stable||candidate.stable);
}
inline bool valid_digest(std::string_view s) {
    if(!s.starts_with("sha256:")||s.size()!=71) return false;
    return s.substr(7).find_first_not_of("0123456789abcdef")==std::string_view::npos;
}
inline constexpr std::string_view installer_name="Monopoly-Retro-Setup-x64.exe";
inline std::string versioned_installer_name(std::string_view tag) {
    if(tag.starts_with('v')) tag.remove_prefix(1);
    return "Monopoly-Retro-"+std::string(tag)+"-Setup-x64.exe";
}
inline constexpr std::string_view release_base="https://github.com/username227/Monopoly-Retro/releases/download/";
inline constexpr std::uint64_t max_installer_bytes=128U*1024U*1024U;
inline bool valid_asset(std::string_view tag,std::string_view name,std::string_view url,
                        std::string_view digest,std::uint64_t size) {
    return parse_version(tag).has_value()&&(name==installer_name||name==versioned_installer_name(tag))&&
        url==std::string(release_base)+std::string(tag)+"/"+std::string(name)&&
        valid_digest(digest)&&size>0&&size<=max_installer_bytes;
}
inline bool valid_installer_url(std::string_view tag,std::string_view url,
                                std::string_view digest,std::uint64_t size) {
    return valid_asset(tag,installer_name,url,digest,size)||
           valid_asset(tag,versioned_installer_name(tag),url,digest,size);
}
} // namespace retro::update
