// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// Counter-Strike Online's own studio models, turned into GoldSrc's version 10 in memory:
// 20 and 21: version 10 with the vertices and the textures encrypted
// 2026: indexed meshes with weighted vertices and BC1 / BC7 textures
namespace CsoStudio
{

constexpr int kGoldSrc = 10;
constexpr int kEncrypted = 20;
constexpr int kEncrypted2 = 21;
constexpr int kIndexed = 2026;

// the version of a studio file, 0 when it is none
int Version(const std::vector<uint8_t>& file);

// path is where the file was, for the textures kept outside it; a version 10 file stays as it is
bool ToGoldSrc(std::vector<uint8_t>& file, const std::filesystem::path& path, std::string& error);

// decrypts, or encrypts, a block in place the way the engine does
void Crypt(uint8_t* data, size_t size, int version, bool encrypt = false);

}  // namespace CsoStudio
