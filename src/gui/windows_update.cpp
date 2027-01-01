#include "windows_update.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <nlohmann/json.hpp>
#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace retro::update {
namespace {
using Bytes=std::vector<unsigned char>;
using Json=nlohmann::json;
constexpr std::size_t max_metadata_bytes=2U*1024U*1024U;
constexpr std::wstring_view api=L"https://api.github.com/repos/username227/Monopoly-Retro/releases?per_page=100";
struct Internet {
    HINTERNET handle{};
    explicit Internet(HINTERNET h):handle(h) {if(!h) throw std::runtime_error("Could not connect to GitHub");}
    ~Internet(){WinHttpCloseHandle(handle);}
    Internet(const Internet&)=delete;
    Internet& operator=(const Internet&)=delete;
};
void require_win(BOOL ok) {if(!ok) throw std::runtime_error("GitHub request failed or timed out");}
Bytes get(std::wstring url,std::size_t limit) {
    URL_COMPONENTS parts{};parts.dwStructSize=sizeof(parts);
    parts.dwHostNameLength=parts.dwUrlPathLength=parts.dwExtraInfoLength=static_cast<DWORD>(-1);
    require_win(WinHttpCrackUrl(url.c_str(),0,0,&parts));
    if(parts.nScheme!=INTERNET_SCHEME_HTTPS||parts.nPort!=INTERNET_DEFAULT_HTTPS_PORT)
        throw std::runtime_error("Update URL is not HTTPS");
    const std::wstring host(parts.lpszHostName,parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath,parts.dwUrlPathLength);
    if(parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo,parts.dwExtraInfoLength);
    Internet session(WinHttpOpen(L"Monopoly-Retro-Updater/1",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0));
    require_win(WinHttpSetTimeouts(session.handle,5000,10000,10000,10000));
    Internet connect(WinHttpConnect(session.handle,host.c_str(),parts.nPort,0));
    Internet request(WinHttpOpenRequest(connect.handle,L"GET",path.c_str(),nullptr,WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE));
    DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    require_win(WinHttpSetOption(request.handle,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy)));
    require_win(WinHttpSendRequest(request.handle,WINHTTP_NO_ADDITIONAL_HEADERS,0,
        WINHTTP_NO_REQUEST_DATA,0,0,0));
    require_win(WinHttpReceiveResponse(request.handle,nullptr));
    DWORD status{},length=sizeof(status);
    require_win(WinHttpQueryHeaders(request.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX,&status,&length,WINHTTP_NO_HEADER_INDEX));
    if(status!=200) throw std::runtime_error("GitHub returned HTTP "+std::to_string(status));
    Bytes bytes;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(90);
    std::array<unsigned char,16384> buffer{};
    for(;;) {
        DWORD count{};
        require_win(WinHttpReadData(request.handle,buffer.data(),static_cast<DWORD>(buffer.size()),&count));
        if(std::chrono::steady_clock::now()>deadline) throw std::runtime_error("Update download timed out");
        if(!count) break;
        if(count>limit-bytes.size()) throw std::runtime_error("Update exceeds allowed size");
        bytes.insert(bytes.end(),buffer.begin(),buffer.begin()+count);
    }
    return bytes;
}
std::string hash(const Bytes& bytes) {
    BCRYPT_ALG_HANDLE algorithm{};
    if(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)!=0)
        throw std::runtime_error("SHA-256 unavailable");
    struct Algorithm {BCRYPT_ALG_HANDLE h;~Algorithm(){BCryptCloseAlgorithmProvider(h,0);}} a{algorithm};
    BCRYPT_HASH_HANDLE handle{};
    if(BCryptCreateHash(algorithm,&handle,nullptr,0,nullptr,0,0)!=0)
        throw std::runtime_error("SHA-256 initialization failed");
    struct Hash {BCRYPT_HASH_HANDLE h;~Hash(){BCryptDestroyHash(h);}} cleanup{handle};
    if(!bytes.empty()&&BCryptHashData(handle,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),0)!=0)
        throw std::runtime_error("SHA-256 calculation failed");
    std::array<unsigned char,32> digest{};
    if(BCryptFinishHash(handle,digest.data(),static_cast<ULONG>(digest.size()),0)!=0)
        throw std::runtime_error("SHA-256 calculation failed");
    std::string out="sha256:";
    constexpr char hex[]="0123456789abcdef";
    for(unsigned char b:digest) {out+=hex[b>>4];out+=hex[b&15];}
    return out;
}
std::optional<Offer> select(const Json& releases,Version current) {
    if(!releases.is_array()) throw std::runtime_error("Invalid GitHub release response");
    std::optional<Offer> best;
    auto version=current;
    for(const auto& release:releases) {
        try {
            if(!release.is_object()||release.at("draft").get<bool>()) continue;
            const auto tag=release.at("tag_name").get<std::string>();
            const auto candidate=parse_version(tag);
            if(!candidate||!eligible(current,*candidate)||*candidate<=version||
               release.at("prerelease").get<bool>()==candidate->stable) continue;
            const auto& assets=release.at("assets");
            if(!assets.is_array()) continue;
            // Prefer the versioned asset, retaining compatibility with older releases.
            for(const auto& name:{versioned_installer_name(tag),std::string(installer_name)}) {
                std::optional<Offer> match;
                unsigned count=0;
                for(const auto& asset:assets) {
                    if(!asset.is_object()||asset.value("name",std::string{})!=name) continue;
                    ++count;
                    const auto url=asset.at("browser_download_url").get<std::string>();
                    const auto digest=asset.at("digest").get<std::string>();
                    if(!asset.at("size").is_number_unsigned()) continue;
                    const auto size=asset.at("size").get<std::uint64_t>();
                    if(valid_asset(tag,name,url,digest,size)) match=Offer{tag,url,digest,size};
                }
                if(count==1&&match) {best=std::move(match);version=*candidate;break;}
                if(count!=0) break; // Do not conceal malformed or duplicate preferred assets.
            }
        } catch(const Json::exception&) {continue;}
    }
    return best;
}
bool matches(const Bytes& bytes,const Offer& offer) {
    return bytes.size()==offer.size&&hash(bytes)==offer.digest;
}
std::filesystem::path temp_dir() {
    for(unsigned i=0;i<16;++i) {
        std::array<unsigned char,16> random{};
        if(BCryptGenRandom(nullptr,random.data(),static_cast<ULONG>(random.size()),BCRYPT_USE_SYSTEM_PREFERRED_RNG)!=0)
            throw std::runtime_error("Could not create an update directory");
        std::wstring name=L"MonopolyRetro-update-";
        constexpr wchar_t hex[]=L"0123456789abcdef";
        for(unsigned char b:random) {name+=hex[b>>4];name+=hex[b&15];}
        auto path=std::filesystem::temp_directory_path()/name;
        if(std::filesystem::create_directory(path)) return path;
    }
    throw std::runtime_error("Could not create an update directory");
}
Bytes read_installer(const std::filesystem::path& path,std::uint64_t expected) {
    if(expected==0||expected>max_installer_bytes||std::filesystem::file_size(path)!=expected)
        throw std::runtime_error("Downloaded installer size changed");
    Bytes bytes(static_cast<std::size_t>(expected));
    std::ifstream input(path,std::ios::binary);
    if(!input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()))||
       input.peek()!=std::char_traits<char>::eof()) throw std::runtime_error("Could not read installer");
    return bytes;
}
}
std::optional<std::filesystem::path> installed_directory() {
    try {
        constexpr wchar_t key[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\io.github.username227.MonopolyRetro_is1";
        std::array<wchar_t,32768> dir{},exe{};
        DWORD size=static_cast<DWORD>(dir.size()*sizeof(wchar_t));
        if(RegGetValueW(HKEY_CURRENT_USER,key,L"InstallLocation",RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,
            nullptr,dir.data(),&size)!=ERROR_SUCCESS) return {};
        const auto length=GetModuleFileNameW(nullptr,exe.data(),static_cast<DWORD>(exe.size()));
        if(!length||length>=exe.size()||!dir[0]) return {};
        const std::filesystem::path location(dir.data()),running(exe.data());
        if(!std::filesystem::equivalent(location/L"monopoly-gui.exe",running)) return {};
        return std::filesystem::canonical(location);
    } catch(const std::exception&) {return {};}
}
Result check(std::string_view current) {
    try {
        const auto version=parse_version(current);
        if(!version) throw std::runtime_error("Current build has no supported release version");
        const auto bytes=get(std::wstring(api),max_metadata_bytes);
        return {select(Json::parse(bytes.begin(),bytes.end()),*version),{},{}};
    } catch(const std::exception& e) {return {{},{},e.what()};}
}
Result download(const Offer& offer) {
    std::filesystem::path directory;
    try {
        if(!valid_installer_url(offer.tag,offer.url,offer.digest,offer.size))
            throw std::runtime_error("Invalid installer metadata");
        const auto bytes=get(std::wstring(offer.url.begin(),offer.url.end()),static_cast<std::size_t>(offer.size));
        if(!matches(bytes,offer)) throw std::runtime_error("Installer size or SHA-256 verification failed");
        directory=temp_dir();
        const auto path=directory/L"Monopoly-Retro-Setup-x64.exe";
        std::ofstream output(path,std::ios::binary|std::ios::trunc);
        output.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        output.close();
        if(!output) throw std::runtime_error("Could not save verified installer");
        return {offer,path,{}};
    } catch(const std::exception& e) {
        if(!directory.empty()) {std::error_code ec;std::filesystem::remove_all(directory,ec);}
        return {{},{},e.what()};
    }
}
bool launch(const std::filesystem::path& installer,const Offer& offer,std::string& error) {
    try {
        const auto dir=installed_directory();
        if(!dir) throw std::runtime_error("The current executable is not an installed copy");
        if(!valid_installer_url(offer.tag,offer.url,offer.digest,offer.size)||
           !matches(read_installer(installer,offer.size),offer))
            throw std::runtime_error("Installer verification failed before launch");
        auto command=L"\""+installer.wstring()+L"\" /SILENT /NORESTART /NOCLOSEAPPLICATIONS /MONOPOLYUPDATE=1 /PARENTPID="+
            std::to_wstring(GetCurrentProcessId())+L" /DIR=\""+dir->wstring()+L"\"";
        STARTUPINFOW startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION process{};
        if(!CreateProcessW(installer.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,
            dir->c_str(),&startup,&process)) throw std::runtime_error("Could not launch verified installer");
        CloseHandle(process.hThread);CloseHandle(process.hProcess);return true;
    } catch(const std::exception& e) {error=e.what();return false;}
}
void test_policy() {
    const auto test=[](bool ok){if(!ok) throw std::runtime_error("Windows updater policy regression");};
    const auto beta=parse_version("0.1.0-beta.1"),stable=parse_version("0.1.0");
    test(beta&&stable&&eligible(*beta,*stable)&&!eligible(*stable,*beta));
    test(!parse_version("v0.1.0-beta.0")&&!parse_version("0.1.0-beta.01")&&!parse_version("0.1.0-rc.1"));
    test(eligible(*beta,*parse_version("v0.1.0-beta.10")));
    test(!eligible(*stable,*parse_version("v0.2.0-beta.1")));
    const Bytes bytes{'a','b','c'};
    const std::string digest="sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    test(hash(bytes)==digest);
    const auto release=[&](std::string tag,bool draft,bool pre) {
        return Json{{"tag_name",tag},{"draft",draft},{"prerelease",pre},{"assets",Json::array({
            {{"name",installer_name},{"browser_download_url",std::string(release_base)+tag+"/"+std::string(installer_name)},
             {"digest",digest},{"size",std::uint64_t{3}}}})}};
    };
    auto list=Json::array({release("v0.1.0-beta.2",false,true),release("v0.1.0-beta.10",false,true),
        release("v9.0.0",true,false)});
    const auto found=select(list,*beta);
    test(found&&found->tag=="v0.1.0-beta.10"&&matches(bytes,*found)&&!matches(Bytes{'a','b','d'},*found));
    list[1]["assets"][0]["digest"]="sha256:bad";
    test(select(list,*beta)->tag=="v0.1.0-beta.2");
    list[0]["assets"][0]["browser_download_url"]="https://example.org/evil.exe";
    test(!select(list,*beta));
    test(!select(Json::array({release("v0.2.0-beta.1",false,true)}),*stable));
    auto next=release("v0.9.2",false,false);
    const auto name=versioned_installer_name("v0.9.2");
    const auto url=std::string(release_base)+"v0.9.2/"+name;
    auto asset=next["assets"][0];
    asset["name"]=name;
    asset["browser_download_url"]=url;
    next["assets"].push_back(asset);
    const auto offer=select(Json::array({next}),*stable);
    test(offer&&offer->url==url&&valid_installer_url(offer->tag,offer->url,offer->digest,offer->size));
    test(!valid_installer_url("v0.9.3",url,digest,3));
    next["assets"].push_back(asset);
    test(!select(Json::array({next}),*stable));
}
}
