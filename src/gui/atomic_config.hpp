#pragma once
#include "property_game/dice.hpp"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace retro {
// A persistent lock file is harmless; OS ownership is released even on crash.
// Never delete the lock file, which could let another process lock a different inode.
class ConfigLock {
public:
    explicit ConfigLock(const std::filesystem::path& file) {
        auto lock=file;lock+=".lock";
        if(!file.parent_path().empty()) std::filesystem::create_directories(file.parent_path());
#if defined(_WIN32)
        handle_=CreateFileW(lock.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(handle_==INVALID_HANDLE_VALUE) throw std::runtime_error("Configuration is busy or cannot be locked");
#else
        fd_=::open(lock.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
        if(fd_<0) throw std::runtime_error("Cannot open configuration lock");
        if(::flock(fd_,LOCK_EX|LOCK_NB)!=0) {::close(fd_);throw std::runtime_error("Configuration is busy or cannot be locked");}
#endif
    }
    ~ConfigLock() {
#if defined(_WIN32)
        CloseHandle(handle_);
#else
        ::close(fd_);
#endif
    }
    ConfigLock(const ConfigLock&)=delete;
    ConfigLock& operator=(const ConfigLock&)=delete;
private:
#if defined(_WIN32)
    HANDLE handle_=INVALID_HANDLE_VALUE;
#else
    int fd_=-1;
#endif
};

// Same-volume exclusive staging, atomic replacement and cleanup on failure.
template<class Writer>
void write_config(const std::filesystem::path& file,Writer writer) {
    auto parent=file.parent_path();if(parent.empty()) parent=".";
    std::filesystem::create_directories(parent);
    std::filesystem::path staging;
    for(unsigned attempt=0;attempt<16;++attempt) {
        const auto candidate=parent/(".config-"+std::to_string(property_game::new_game_seed()));
        std::error_code error;
        if(std::filesystem::create_directory(candidate,error)) {staging=candidate;break;}
        if(error&&error!=std::errc::file_exists) throw std::runtime_error("Cannot reserve configuration staging: "+error.message());
    }
    if(staging.empty()) throw std::runtime_error("Cannot reserve configuration staging");
    struct Cleanup {
        std::filesystem::path path;
        ~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}
    } cleanup{staging};
    const auto payload=staging/"payload";
    std::ofstream out(payload,std::ios::binary|std::ios::trunc);
    if(!out) throw std::runtime_error("Cannot open configuration staging");
    writer(out);out.flush();out.close();
    if(!out) throw std::runtime_error("Cannot finish configuration write");
    std::error_code error;std::filesystem::rename(payload,file,error);
    if(error) throw std::runtime_error("Cannot replace configuration: "+error.message());
}
}
