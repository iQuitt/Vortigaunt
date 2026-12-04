// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/converters/IConverter.h"
#include "plugin/VortigauntPlugin.h"

struct ModelPluginOptions
{
    bool ExportMeshes = true;
    bool ExportAnimations = true;
    bool ExportSkeleton = true;
    bool ExportMaterials = true;
    bool MirrorUVY = true;
    bool DeveloperMode = false;
};

struct ModelPluginProbe
{
    int MeshCount = 0;
    int AnimationCount = 0;
    int PolygonCount = 0;
};

// a lightmapped triangle of a room model
struct LitTriangle
{
    float position[3][3];
    float normal[3][3];
    float uv[3][2];
    int lightmap;  // index into the room's lightmaps
};

// a model format read by a plugin, converting to SMD
class ModelPlugin : public IConverter
{
public:
    explicit ModelPlugin(const VtModelFormat* format);

    // the plugin for this file or extension (".xyz"), or null
    static std::unique_ptr<ModelPlugin> ForFile(const std::string& pathOrExtension);
    static std::vector<std::unique_ptr<ModelPlugin>> All();
    // why there is no plugin for the extension, for the log
    static std::string MissingMessage(const std::string& pathOrExtension);
    // every extension the plugins read, as ".xyz"
    static std::vector<std::string> AllExtensions();

    const char* Name() const override;
    bool CanConvert(const std::string& path) const override;
    std::vector<std::string> Extensions() const;
    // writes <outputDir>/<name>/<name>.smd and its textures
    ConvertResult ConvertFile(const std::string& inputPath, const std::string& outputDir) override;

    void SetOptions(const ModelPluginOptions& options) { m_options = options; }

    bool ConvertModel(const std::string& inputPath, const std::string& smdPath, std::string* error = nullptr) const;
    // skeletonPath: the model the animation plays on, when the file has no skeleton of its own
    bool ConvertAnimation(const std::string& inputPath, const std::string& smdPath, int index, const std::string& skeletonPath = {}, std::string* error = nullptr) const;
    std::vector<std::string> AnimationNames(const std::string& inputPath) const;
    // the animations to offer with a model: name and file, the file empty for one inside the model
    std::vector<std::pair<std::string, std::string>> AnimationSources(const std::string& inputPath) const;
    bool Probe(const std::string& inputPath, ModelPluginProbe& probe) const;
    // false when the plugin cannot or the room has no lightmapped triangles
    bool ReadRoomLight(const std::string& inputPath, std::vector<LitTriangle>& triangles, std::vector<std::string>& lightmaps) const;

private:
    VtModelOptions options() const;
    std::string errorText(int result) const;

    const VtModelFormat* m_format;
    ModelPluginOptions m_options;
};
