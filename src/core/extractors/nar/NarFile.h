// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

// One file in a Nexon archive
struct NarEntry
{
    std::string path;       // UTF-8, as the game names it
    std::string rawPath;    // the stored EUC-KR bytes; the key of an encoded file is made from them
    int32_t storage = 0;    // 0 stored, 1 encoded, 2 encoded and compressed
    uint32_t offset = 0;
    uint32_t storedSize = 0;
    uint32_t size = 0;
    int32_t modified = 0;   // seconds since 1970
    uint32_t crc = 0;       // CRC-32 of the stored bytes
};

// Nexon archive (.nar), the archive of the first Counter-Strike Online releases
class NarFile
{
public:
    bool Load(const std::string& path);
    const std::vector<NarEntry>& GetEntries() const { return m_entries; }
    bool Read(const NarEntry& entry, std::vector<uint8_t>& data) const;
    const std::string& GetError() const { return m_error; }

    // the compression of stored files: literal runs and back references into the last 8K
    static bool Decompress(const std::vector<uint8_t>& in, size_t size, std::vector<uint8_t>& out);
    // the XOR key of an encoded file
    static void FileKey(const std::string& rawPath, uint8_t key[16]);

private:
    mutable std::ifstream m_file;
    uint64_t m_fileSize = 0;
    std::vector<NarEntry> m_entries;
    std::string m_error;
};
