#include "flash_module.h"

#include "zohar/zlog.h"

#include <SDL3/SDL.h>

#include <filesystem>
#include <mutex>
#include <string>

namespace {

#if defined(_WIN32)
const char kFile[] = "zohar-flash.dll";
#elif defined(__APPLE__)
const char kFile[] = "zohar-flash.dylib";
#else
const char kFile[] = "zohar-flash.so";
#endif

FlashModule g_module;
bool g_loaded = false;
std::once_flag g_once;

std::string resolve_module_path() {
    if (const char *env = SDL_getenv("ZOHAR_FLASH_MODULE"); env && env[0])
        return env;
    const char *base = SDL_GetBasePath();
    if (!base || !base[0])
        return {};
    return std::string(base) + kFile;
}

} // namespace

bool flash_module_available() {
    const std::string p = resolve_module_path();
    if (p.empty())
        return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(
        std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(p.data()), p.size())), ec);
}

const FlashModule *flash_module(int log) {
    std::call_once(g_once, [log]() {
        const std::string path = resolve_module_path();
        if (path.empty()) {
            zlog_write(log, ZLOG_WARN, "the Flash module path could not be resolved");
            return;
        }
        SDL_SharedObject *library = SDL_LoadObject(path.c_str());
        if (!library) {
            zlog_write(log, ZLOG_WARN, "the Flash module %s cannot be loaded: %s", path.c_str(), SDL_GetError());
            return;
        }
        FlashModule m;
        m.zfl_interface_version =
            reinterpret_cast<decltype(m.zfl_interface_version)>(SDL_LoadFunction(library, "zfl_interface_version"));
        if (!m.zfl_interface_version) {
            zlog_write(log, ZLOG_WARN, "the Flash module lacks zfl_interface_version");
            SDL_UnloadObject(library);
            return;
        }
        if (m.zfl_interface_version() != ZFL_INTERFACE_VERSION) {
            zlog_write(log, ZLOG_WARN, "the Flash module is of another version");
            SDL_UnloadObject(library);
            return;
        }
        bool complete = true;
#define FLASH_MODULE_FIND(name)                                                                                        \
    m.name = reinterpret_cast<decltype(m.name)>(SDL_LoadFunction(library, #name));                                     \
    if (!m.name) {                                                                                                     \
        zlog_write(log, ZLOG_WARN, "the Flash module lacks %s", #name);                                                \
        complete = false;                                                                                              \
    }
        FLASH_MODULE_FUNCTIONS(FLASH_MODULE_FIND)
#undef FLASH_MODULE_FIND
        if (!complete) {
            SDL_UnloadObject(library);
            return;
        }
        g_module = m;
        g_loaded = true;
    });
    return g_loaded ? &g_module : nullptr;
}
