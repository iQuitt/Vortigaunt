// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "core/plugins/PluginManager.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <set>
#include <system_error>

#include "core/VortigauntLog.h"
#include "core/VortigauntVersion.h"
#include "utils/FileIO.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace
{
std::mutex g_mutex;

void hostLog(void*, int level, const char* text)
{
    if (text)
        VortigauntLog::LogInternal(std::string(text), level == VT_LOG_DEBUG);
}

const VtHost& host()
{
    static const VtHost value = { sizeof(VtHost), VORTIGAUNT_PLUGIN_ABI, VORTIGAUNT_VERSION_STRING, nullptr, hostLog };
    return value;
}

std::filesystem::path programFolder()
{
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) return {};
    path.resize(length);
    return std::filesystem::path(path).parent_path();
#else
    std::error_code ec;
    return std::filesystem::read_symlink("/proc/self/exe", ec).parent_path();
#endif
}

#ifdef _WIN32
const char* kLibraryExtension = ".dll";

std::string lastSystemError()
{
    const DWORD code = GetLastError();
    if (code == ERROR_MOD_NOT_FOUND) return "a DLL it needs is missing (error 126); put its DLLs in the plugin's folder";
    if (code == ERROR_BAD_EXE_FORMAT) return "it is not a 64-bit DLL (error 193)";
    return "Windows error " + std::to_string(code);
}

void* openLibrary(const std::filesystem::path& path, std::string& error)
{
    // the plugin's own folder first, for the DLLs it brings, then the program's folder
    HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!module)
        module = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);  // PATH too, as in a build folder
    if (!module) error = lastSystemError();
    return module;
}

void* findSymbol(void* library, const char* name)
{
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
}
#else
const char* kLibraryExtension = ".so";

void* openLibrary(const std::filesystem::path& path, std::string& error)
{
    void* library = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!library)
    {
        const char* reason = dlerror();
        error = reason ? reason : "dlopen failed";
    }
    return library;
}

void* findSymbol(void* library, const char* name)
{
    return dlsym(library, name);
}
#endif

bool hasText(const char* text)
{
    return text && *text;
}

// the version 1 fields of a model format, checked before any of them is used
std::string checkModelFormat(const VtModelFormat* format)
{
    if (!format) return "a model format is null";
    if (format->size < offsetof(VtModelFormat, extension) + sizeof(format->extension)) return "a model format is too small for this program";
    if (!hasText(format->id) || !hasText(format->name) || !hasText(format->extensions)) return "a model format has no id, name or extensions";
    if (!format->convertModel) return std::string("model format ") + format->id + " cannot convert models";
    return {};
}
}

PluginManager& PluginManager::Instance()
{
    static PluginManager manager;
    return manager;
}

std::string PluginManager::Folder()
{
    if (const char* folder = std::getenv("VORTIGAUNT_PLUGIN_DIR"); folder && *folder)
        return folder;
    const std::filesystem::path program = programFolder();
    return program.empty() ? std::string() : FileIO::fromPath(program / "plugins");
}

const char* PluginManager::Credits(const VtPlugin* plugin)
{
    if (!plugin || plugin->size < offsetof(VtPlugin, credits) + sizeof(plugin->credits) || !hasText(plugin->credits)) return nullptr;
    return plugin->credits;
}

void PluginManager::load()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (m_loaded) return;
    m_loaded = true;

    const std::string folder = Folder();
    std::error_code ec;
    if (folder.empty() || !std::filesystem::is_directory(FileIO::toPath(folder), ec))
        return;

    // a plugin is plugins/<name>/<name>.dll, so the DLLs it brings beside it are not taken for plugins
    std::vector<std::filesystem::path> candidates;
    for (const auto& entry : std::filesystem::directory_iterator(FileIO::toPath(folder), ec))
    {
        if (!entry.is_directory(ec)) continue;
        std::filesystem::path library = entry.path() / entry.path().filename();
        library += kLibraryExtension;
        if (std::filesystem::is_regular_file(library, ec))
            candidates.push_back(library);
    }
    std::sort(candidates.begin(), candidates.end());
    for (const std::filesystem::path& candidate : candidates)
        loadFile(FileIO::fromPath(candidate));
}

void PluginManager::loadFile(const std::string& path)
{
    auto fail = [&](const std::string& reason) { m_failures.push_back({ path, reason }); };

    std::string error;
    void* library = openLibrary(FileIO::toPath(path), error);
    if (!library) return fail(error);

    // a library that was loaded stays loaded even when it is refused: its init may have started something
    const auto init = reinterpret_cast<VtPluginInitFunction>(findSymbol(library, VORTIGAUNT_PLUGIN_ENTRY));
    if (!init) return fail(std::string("it does not export ") + VORTIGAUNT_PLUGIN_ENTRY);

    const VtPlugin* plugin = init(&host());
    if (!plugin) return fail("the plugin refused to start");
    if (plugin->size < offsetof(VtPlugin, modelFormats) + sizeof(plugin->modelFormats)) return fail("its description is too small for this program");
    if (plugin->abi != VORTIGAUNT_PLUGIN_ABI)
        return fail("it was built for plugin interface " + std::to_string(plugin->abi) + ", this program has " + std::to_string(VORTIGAUNT_PLUGIN_ABI));
    if (!hasText(plugin->id) || !hasText(plugin->name)) return fail("it has no id or name");
    for (const LoadedPlugin& loaded : m_plugins)
        if (std::string(loaded.plugin->id) == plugin->id) return fail(std::string("another plugin already has the id ") + plugin->id);
    if (plugin->modelFormatCount < 0 || plugin->modelFormatCount > 256 || (plugin->modelFormatCount > 0 && !plugin->modelFormats))
        return fail("its model format list is broken");
    for (int32_t i = 0; i < plugin->modelFormatCount; ++i)
        if (const std::string problem = checkModelFormat(plugin->modelFormats[i]); !problem.empty()) return fail(problem);

    m_plugins.push_back({ path, plugin });
}

void PluginManager::LogStatus()
{
    load();
    if (m_plugins.empty() && m_failures.empty())
    {
        const std::string folder = Folder();
        VortigauntLog::Vortigaunt_Printf("No plugins in " + (folder.empty() ? std::string("the plugins folder") : folder));
        return;
    }
    for (const LoadedPlugin& loaded : m_plugins)
    {
        const VtPlugin* plugin = loaded.plugin;
        std::string formats;
        for (int32_t i = 0; i < plugin->modelFormatCount; ++i)
        {
            std::string extensions = plugin->modelFormats[i]->extensions;
            std::replace(extensions.begin(), extensions.end(), ';', ' ');
            formats += (formats.empty() ? "" : " ") + extensions;
        }
        VortigauntLog::Vortigaunt_Printf("^2Plugin loaded:^7 " + std::string(plugin->name) + (hasText(plugin->version) ? std::string(" ") + plugin->version : std::string())
                                         + (formats.empty() ? std::string() : " (" + formats + ")") + " - " + loaded.path);
    }
    for (const PluginLoadFailure& failure : m_failures)
        VortigauntLog::Vortigaunt_Printf("ERROR: Plugin " + failure.path + " failed to load: " + failure.reason);
}

const std::vector<LoadedPlugin>& PluginManager::Plugins()
{
    load();
    return m_plugins;
}

const std::vector<PluginLoadFailure>& PluginManager::Failures()
{
    load();
    return m_failures;
}

std::vector<const VtModelFormat*> PluginManager::ModelFormats()
{
    std::vector<const VtModelFormat*> formats;
    std::set<std::string> ids;
    for (const LoadedPlugin& loaded : Plugins())
        for (int32_t i = 0; i < loaded.plugin->modelFormatCount; ++i)
        {
            const VtModelFormat* format = loaded.plugin->modelFormats[i];
            if (ids.insert(format->id).second) formats.push_back(format);  // the first plugin with an id keeps it
        }
    return formats;
}

const VtModelFormat* PluginManager::ModelFormatFor(const std::string& path)
{
    // a path, or an extension alone as ".xyz"
    std::string extension = FileIO::lowerExtension(path);
    if (extension.empty() && !path.empty() && path.front() == '.')
        for (char c : path) extension += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (const VtModelFormat* format : ModelFormats())
    {
        const std::string list = std::string(";") + format->extensions + ";";
        if (!extension.empty() && list.find(";" + extension + ";") != std::string::npos) return format;
    }
    return nullptr;
}

const VtModelFormat* PluginManager::ModelFormatById(const std::string& id)
{
    for (const VtModelFormat* format : ModelFormats())
        if (id == format->id) return format;
    return nullptr;
}
