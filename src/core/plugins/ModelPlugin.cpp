// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "core/plugins/ModelPlugin.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <system_error>

#include "core/VortigauntLog.h"
#include "core/plugins/PluginManager.h"
#include "utils/FileIO.h"

static_assert(sizeof(LitTriangle) == sizeof(VtLitTriangle), "LitTriangle and VtLitTriangle must match");

ModelPlugin::ModelPlugin(const VtModelFormat* format)
    : m_format(format)
{
}

std::unique_ptr<ModelPlugin> ModelPlugin::ForFile(const std::string& pathOrExtension)
{
    const VtModelFormat* format = PluginManager::Instance().ModelFormatFor(pathOrExtension);
    return format ? std::make_unique<ModelPlugin>(format) : nullptr;
}

std::vector<std::unique_ptr<ModelPlugin>> ModelPlugin::All()
{
    std::vector<std::unique_ptr<ModelPlugin>> plugins;
    for (const VtModelFormat* format : PluginManager::Instance().ModelFormats())
        plugins.push_back(std::make_unique<ModelPlugin>(format));
    return plugins;
}

std::string ModelPlugin::MissingMessage(const std::string& pathOrExtension)
{
    std::string extension = FileIO::lowerExtension(pathOrExtension);
    if (extension.empty()) extension = pathOrExtension;
    const std::string folder = PluginManager::Folder();
    return "no plugin reads " + extension + " files; put its plugin in " + (folder.empty() ? std::string("the plugins folder") : folder);
}

std::vector<std::string> ModelPlugin::Extensions() const
{
    std::vector<std::string> extensions;
    std::string list = m_format->extensions;
    size_t start = 0;
    while (start <= list.size())
    {
        const size_t end = std::min(list.find(';', start), list.size());
        if (end > start) extensions.push_back(list.substr(start, end - start));
        start = end + 1;
    }
    return extensions;
}

std::vector<std::string> ModelPlugin::AllExtensions()
{
    std::vector<std::string> extensions;
    for (const auto& plugin : All())
        for (const std::string& extension : plugin->Extensions()) extensions.push_back(extension);
    return extensions;
}

const char* ModelPlugin::Name() const
{
    return m_format->name;
}

bool ModelPlugin::CanConvert(const std::string& path) const
{
    return PluginManager::Instance().ModelFormatFor(path) == m_format;
}

VtModelOptions ModelPlugin::options() const
{
    VtModelOptions options = {};
    options.size = sizeof(options);
    options.exportMeshes = m_options.ExportMeshes;
    options.exportAnimations = m_options.ExportAnimations;
    options.exportSkeleton = m_options.ExportSkeleton;
    options.exportMaterials = m_options.ExportMaterials;
    options.mirrorUvY = m_options.MirrorUVY;
    options.developerMode = m_options.DeveloperMode || VortigauntLog::isDeveloperMode();
    return options;
}

std::string ModelPlugin::errorText(int result) const
{
    if (m_format->lastError)
        if (const char* text = m_format->lastError(); text && *text) return text;
    switch (result)
    {
    case VT_ERROR_INPUT: return "Invalid input file";
    case VT_ERROR_LOAD: return std::string("Failed to load the ") + m_format->id + " file";
    case VT_ERROR_NO_MESH: return "Nothing to convert in the file";
    case VT_ERROR_UNSUPPORTED: return std::string("The ") + m_format->name + " plugin cannot do this";
    default: return "Export failed";
    }
}

bool ModelPlugin::ConvertModel(const std::string& inputPath, const std::string& smdPath, std::string* error) const
{
    const VtModelOptions settings = options();
    const int result = m_format->convertModel(inputPath.c_str(), smdPath.c_str(), &settings);
    if (result != VT_OK && error) *error = errorText(result);
    return result == VT_OK;
}

bool ModelPlugin::ConvertAnimation(const std::string& inputPath, const std::string& smdPath, int index, const std::string& skeletonPath, std::string* error) const
{
    if (!m_format->convertAnimation)
    {
        if (error) *error = errorText(VT_ERROR_UNSUPPORTED);
        return false;
    }
    const VtModelOptions settings = options();
    const int result = m_format->convertAnimation(inputPath.c_str(), smdPath.c_str(), index, skeletonPath.empty() ? nullptr : skeletonPath.c_str(), &settings);
    if (result != VT_OK && error) *error = errorText(result);
    return result == VT_OK;
}

std::vector<std::string> ModelPlugin::AnimationNames(const std::string& inputPath) const
{
    std::vector<std::string> names;
    if (!m_format->animationNames) return names;
    m_format->animationNames(inputPath.c_str(), [](void* context, const char* text) {
        static_cast<std::vector<std::string>*>(context)->push_back(text ? text : "");
    }, &names);
    return names;
}

std::vector<std::pair<std::string, std::string>> ModelPlugin::AnimationSources(const std::string& inputPath) const
{
    std::vector<std::pair<std::string, std::string>> sources;
    // a plugin built before animationSources was added has a smaller struct
    if (m_format->size < offsetof(VtModelFormat, animationSources) + sizeof(m_format->animationSources) || !m_format->animationSources)
    {
        for (const std::string& name : AnimationNames(inputPath)) sources.emplace_back(name, std::string());
        return sources;
    }
    m_format->animationSources(inputPath.c_str(), [](void* context, const char* name, const char* path) {
        static_cast<std::vector<std::pair<std::string, std::string>>*>(context)->emplace_back(name ? name : "", path ? path : "");
    }, &sources);
    return sources;
}

bool ModelPlugin::Probe(const std::string& inputPath, ModelPluginProbe& probe) const
{
    if (!m_format->probe) return false;
    VtModelProbe value = {};
    value.size = sizeof(value);
    if (m_format->probe(inputPath.c_str(), &value) != VT_OK) return false;
    probe.MeshCount = value.meshCount;
    probe.AnimationCount = value.animationCount;
    probe.PolygonCount = value.polygonCount;
    return true;
}

bool ModelPlugin::ReadRoomLight(const std::string& inputPath, std::vector<LitTriangle>& triangles, std::vector<std::string>& lightmaps) const
{
    if (!m_format->extension) return false;
    const auto* room = static_cast<const VtRoomLightExtension*>(m_format->extension(VT_EXTENSION_ROOM_LIGHT));
    if (!room || room->size < sizeof(VtRoomLightExtension) || !room->read) return false;

    struct Context
    {
        std::vector<LitTriangle>* triangles;
        std::vector<std::string>* lightmaps;
    } context = { &triangles, &lightmaps };
    triangles.clear();
    lightmaps.clear();
    const int result = room->read(inputPath.c_str(),
        [](void* context, const VtLitTriangle* triangle) {
            LitTriangle copy;
            std::memcpy(&copy, triangle, sizeof(copy));
            static_cast<Context*>(context)->triangles->push_back(copy);
        },
        [](void* context, const char* path) { static_cast<Context*>(context)->lightmaps->push_back(path ? path : ""); },
        &context);
    if (result != VT_OK)
    {
        triangles.clear();
        lightmaps.clear();
    }
    return result == VT_OK && !triangles.empty();
}

ConvertResult ModelPlugin::ConvertFile(const std::string& inputPath, const std::string& outputDir)
{
    ConvertResult result;
    const std::filesystem::path input = FileIO::toPath(inputPath);
    const std::filesystem::path folder = FileIO::toPath(outputDir) / input.stem();
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    result.outputFolder = FileIO::fromPath(folder);

    std::filesystem::path smd = folder / input.filename();
    smd.replace_extension(".smd");
    if (ConvertModel(inputPath, FileIO::fromPath(smd), &result.error))
    {
        result.ok = true;
        VortigauntLog::Vortigaunt_Printf("Exporting SMD: ^4" + FileIO::fromPath(smd.filename()) + "^7");
        return result;
    }
    VortigauntLog::Vortigaunt_Printf("  ^1FAILED:^7 " + result.error);
    return result;
}
