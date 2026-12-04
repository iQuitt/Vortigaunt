// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

// The plugin interface of Vortigaunt. A plugin is a DLL (.so on Linux) in the "plugins" folder next to the program
// that exports VortigauntPluginInit. Only plain C crosses the boundary, so a plugin can be built with another
// compiler, another C runtime or another Qt than Vortigaunt's.
//
// Rules for both sides:
// - Every string is UTF-8 and ends with a zero. Paths are UTF-8 too.
// - Memory is freed by whoever allocated it. Lists are handed over one item at a time through callbacks, and the
//   receiver copies what it keeps.
// - Every struct starts with its size in bytes. A newer side reads only the fields an older side's size covers, so
//   fields are only ever added at the end.
// - The plugin stays loaded until the program ends.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#define VORTIGAUNT_PLUGIN_EXPORT __declspec(dllexport)
#else
#define VORTIGAUNT_PLUGIN_EXPORT __attribute__((visibility("default")))
#endif

// raised only when an old plugin can no longer work with the program
#define VORTIGAUNT_PLUGIN_ABI 1

// the exported entry point's name, as the program looks it up
#define VORTIGAUNT_PLUGIN_ENTRY "VortigauntPluginInit"

// results of the plugin's functions
enum VtResult
{
    VT_OK = 0,
    VT_ERROR_INPUT = 1,       // the file is missing or is not of this format
    VT_ERROR_LOAD = 2,        // the file could not be read
    VT_ERROR_NO_MESH = 3,     // the file has nothing to convert
    VT_ERROR_EXPORT = 4,      // writing the output failed
    VT_ERROR_UNSUPPORTED = 5, // the plugin cannot do this
};

enum VtLogLevel
{
    VT_LOG_INFO = 0,  // the program colours lines that start with "ERROR:" or "WARNING:"
    VT_LOG_DEBUG = 1, // shown in developer mode only
};

typedef void (*VtStringSink)(void* context, const char* text);
// an animation that goes with a model: path is null for one inside the model's own file
typedef void (*VtAnimationSourceSink)(void* context, const char* name, const char* path);

// what the program gives the plugin
typedef struct VtHost
{
    uint32_t size;
    uint32_t abi;
    const char* programVersion;
    void* context;
    void (*log)(void* context, int level, const char* text);
} VtHost;

typedef struct VtModelOptions
{
    uint32_t size;
    int32_t exportMeshes;
    int32_t exportAnimations;
    int32_t exportSkeleton;
    int32_t exportMaterials;
    int32_t mirrorUvY;     // flip V of the texture coordinates
    int32_t developerMode; // log more
} VtModelOptions;

typedef struct VtModelProbe
{
    uint32_t size;
    int32_t meshCount;
    int32_t animationCount;
    int32_t polygonCount;
} VtModelProbe;

// a model format a plugin reads, converting it to GoldSrc SMD
typedef struct VtModelFormat
{
    uint32_t size;
    const char* id;         // short and unique, as "xyz"
    const char* name;       // shown to the user, as "XYZ models"
    const char* extensions; // lower case with the dot, separated by ';', as ".xyz;.xyzb"

    // what the file holds; any function may be null when the plugin cannot do it
    int (*probe)(const char* path, VtModelProbe* probe);
    // the file's animation names, in order, through the sink
    int (*animationNames)(const char* path, VtStringSink sink, void* context);
    // the mesh and skeleton as a reference SMD, with its textures written beside it
    int (*convertModel)(const char* path, const char* smdPath, const VtModelOptions* options);
    // one animation as a SMD; skeletonPath is the model it plays on, or null when the file has its own skeleton
    int (*convertAnimation)(const char* path, const char* smdPath, int32_t index, const char* skeletonPath, const VtModelOptions* options);
    // why the last call on this thread failed, or null
    const char* (*lastError)(void);
    // a table of more functions by a versioned name, as "metin2.room_light.1", or null when the plugin has none
    const void* (*extension)(const char* name);
    // the animations to offer with the model: its own and files beside it that play on it; may be null
    int (*animationSources)(const char* path, VtAnimationSourceSink sink, void* context);
} VtModelFormat;

typedef struct VtPlugin
{
    uint32_t size;
    uint32_t abi; // VORTIGAUNT_PLUGIN_ABI the plugin was built with
    const char* id;
    const char* name;
    const char* version;
    const char* author;
    int32_t modelFormatCount;
    const VtModelFormat* const* modelFormats;
    const char* credits; // shown in About, one per line, as the libraries the plugin uses; may be null
} VtPlugin;

// called once when the program loads the plugin; null refuses to load. host stays valid while the program runs.
typedef const VtPlugin* (*VtPluginInitFunction)(const VtHost* host);

// ---- extensions ----

// "metin2.room_light.1": the lightmapped triangles of a Metin2 dungeon room
typedef struct VtLitTriangle
{
    float position[3][3];
    float normal[3][3];
    float uv[3][2];
    int32_t lightmap; // index into the lightmap pictures, in the order they were given
} VtLitTriangle;

typedef void (*VtLitTriangleSink)(void* context, const VtLitTriangle* triangle);

typedef struct VtRoomLightExtension
{
    uint32_t size;
    // the triangles and the lightmap pictures' paths; VT_ERROR_NO_MESH when the room has none
    int (*read)(const char* path, VtLitTriangleSink triangles, VtStringSink lightmaps, void* context);
} VtRoomLightExtension;

#define VT_EXTENSION_ROOM_LIGHT "metin2.room_light.1"

#ifdef __cplusplus
}
#endif
