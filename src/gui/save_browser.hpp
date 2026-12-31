#pragma once
#include "property_game/session_save.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace retro {
enum class SaveKind { manual,automatic,quick };
struct SaveEntry {
    std::filesystem::path path;
    std::string name;
    SaveKind kind{};
    std::filesystem::file_time_type modified{};
};
inline std::filesystem::path named_save_path(const std::filesystem::path& root,std::string_view name) {
    if(name.empty()||name.size()>48||name.find_first_not_of(' ')==std::string_view::npos)
        throw std::invalid_argument("Enter a save name (1-48 characters)");
    constexpr std::string_view hex="0123456789abcdef";
    std::string encoded="n-";
    for(const char raw:name) {
        const auto c=static_cast<unsigned char>(raw);
        if(c<32||c>126) throw std::invalid_argument("Use printable characters for the save name");
        encoded.push_back(hex[c>>4U]);encoded.push_back(hex[c&15U]);
    }
    return root/"manual"/(encoded+".mretro");
}
inline std::string save_display_name(const std::filesystem::path& p) {
    const auto stem=p.stem().string();
    if(!stem.starts_with("n-")||stem.size()%2!=0||stem.size()==2) return stem;
    constexpr std::string_view hex="0123456789abcdef";
    std::string name;
    for(std::size_t i=2;i<stem.size();i+=2) {
        const auto hi=hex.find(stem[i]),lo=hex.find(stem[i+1]);
        if(hi==std::string_view::npos||lo==std::string_view::npos) return stem;
        const auto c=hi*16+lo;
        if(c<32||c>126) return stem;
        name.push_back(static_cast<char>(c));
    }
    return name;
}
inline std::vector<SaveEntry> list_saves(const std::filesystem::path& root) {
    std::vector<SaveEntry> result;
    const auto add=[&](const std::filesystem::path& path,std::string name,SaveKind kind) {
        if(std::filesystem::is_regular_file(std::filesystem::symlink_status(path)))
            result.push_back({path,std::move(name),kind,std::filesystem::last_write_time(path)});
    };
    if(root.empty()) return result;
    if(std::filesystem::is_directory(root/"manual"))
        for(const auto& entry:std::filesystem::directory_iterator(root/"manual"))
            if(entry.path().extension()==".mretro"&&entry.is_regular_file()&&!entry.is_symlink())
                add(entry.path(),save_display_name(entry.path()),SaveKind::manual);
    add(root/"autosave.mretro","Autosave",SaveKind::automatic);
    add(root/"quick.mretro","Quick Save",SaveKind::quick);
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){
        return a.modified!=b.modified?a.modified>b.modified:a.path<b.path;
    });
    return result;
}
inline std::string save_date(std::filesystem::file_time_type when) {
    using namespace std::chrono;
    const auto time=floor<seconds>(system_clock::now()+(when-std::filesystem::file_time_type::clock::now()));
    const auto day=floor<days>(time);
    const year_month_day date{day};
    const hh_mm_ss clock{time-day};
    std::ostringstream out;
    out<<static_cast<int>(date.year())<<'-'<<std::setfill('0')<<std::setw(2)<<static_cast<unsigned>(date.month())
       <<'-'<<std::setw(2)<<static_cast<unsigned>(date.day())<<' '<<std::setw(2)<<clock.hours().count()
       <<':'<<std::setw(2)<<clock.minutes().count()<<" UTC";
    return out.str();
}
inline std::string elapsed_label(std::uint64_t ms) {
    auto seconds=ms/1000;
    std::ostringstream out;out<<seconds/3600<<':'<<std::setfill('0')<<std::setw(2)<<(seconds/60)%60
        <<':'<<std::setw(2)<<seconds%60;
    return out.str();
}
} // namespace retro
