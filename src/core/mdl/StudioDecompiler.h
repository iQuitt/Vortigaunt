// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <string>
#include <vector>

struct DecompileResult
{
    bool ok = false;
    std::string error;
    std::string folder;  // where the files went
    std::string qcPath;
    int smdFiles = 0;
    int textures = 0;
    std::vector<std::vector<std::string>> bodyFiles;
    std::vector<std::string> textureFiles; 
    std::vector<std::string> warnings;
};

struct DecompileOptions
{
    // studiomdl turns a model 90 degrees, as Quake's tools did. Off, the SMDs keep that turn and the QC takes it back
    // with $origin; on, the SMDs face -Y as they were made. Both compile to the same model
    bool turnBack = false;
    // left and right swapped, as in a mirror; bones keep their names
    bool mirror = false;
    // the QC names every file, also those left out
    bool meshes = true, animations = true, textures = true;
};

// onlySequence: the one sequence written, for a quick look; every one without it
DecompileResult DecompileStudioModel(const std::string& mdlPath, const std::string& outputDir, const std::string* onlySequence = nullptr,
                                     const DecompileOptions& options = {});
