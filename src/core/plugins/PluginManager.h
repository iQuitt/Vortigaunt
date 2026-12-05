// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <string>
#include <vector>

#include "plugin/VortigauntPlugin.h"

struct LoadedPlugin
{
    std::string path;
    const VtPlugin* plugin = nullptr;
};

struct PluginLoadFailure
{
    std::string path;
    std::string reason;
};

// finds the plugins once, on first use, and keeps them loaded until the program ends
class PluginManager
{
public:
    static PluginManager& Instance();

    // "plugins" next to the program, or VORTIGAUNT_PLUGIN_DIR when it is set
    static std::string Folder();
    // the plugin's credits, or null when it has none or is older than the field
    static const char* Credits(const VtPlugin* plugin);

    const std::vector<LoadedPlugin>& Plugins();
    const std::vector<PluginLoadFailure>& Failures();
    // writes the loaded plugins and the ones that failed to the log
    void LogStatus();

    // the model format that reads this file's extension, or null
    const VtModelFormat* ModelFormatFor(const std::string& path);
    const VtModelFormat* ModelFormatById(const std::string& id);
    std::vector<const VtModelFormat*> ModelFormats();

private:
    PluginManager() = default;
    void load();
    void loadFile(const std::string& path);

    bool m_loaded = false;
    std::vector<LoadedPlugin> m_plugins;
    std::vector<PluginLoadFailure> m_failures;
};
