#pragma once
#include "update_version.hpp"
#include <filesystem>
#include <optional>
#include <string>

namespace retro::update {
struct Offer {
    std::string tag,url,digest;
    std::uint64_t size{};
};
struct Result {
    std::optional<Offer> offer;
    std::filesystem::path installer;
    std::string error;
};
// All network work is invoked on a worker, not the SDL event thread.
std::optional<std::filesystem::path> installed_directory();
Result check(std::string_view current);
Result download(const Offer& offer);
bool launch(const std::filesystem::path& installer,const Offer& offer,std::string& error);
void test_policy();
}
