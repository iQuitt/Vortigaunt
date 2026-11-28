// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

// Format as documented by NARTools (Da_FileServer, GPL-3.0): https://github.com/SmilexGamer/NARTools

#include "NarFile.h"

#include "utils/FileIO.h"

#include <bzlib.h>

#include <algorithm>
#include <cstring>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <iconv.h>
#endif

namespace
{

constexpr uint32_t kMagic = 0x0052414E;    // "NAR\0"
constexpr uint32_t kVersion = 0x01000000;
constexpr uint32_t kSizeXor = 0x4076551F;  // of the directory size at the end
constexpr uint8_t kDirectoryXor[16] = { 0x19, 0x5B, 0x7B, 0x2C, 0x65, 0x5E, 0x79, 0x25, 0x6E, 0x4B, 0x07, 0x21, 0x62, 0x7F, 0x00, 0x29 };
constexpr uint32_t kMostDirectory = 256u << 20;

template <typename T>
bool readAt(const std::vector<uint8_t>& data, size_t at, T& value)
{
    if (at > data.size() || data.size() - at < sizeof(T)) return false;
    std::memcpy(&value, data.data() + at, sizeof(T));
    return true;
}

bool bunzip(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    bz_stream stream{};
    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK) return false;
    stream.next_in = const_cast<char*>(reinterpret_cast<const char*>(in.data()));
    stream.avail_in = static_cast<unsigned>(in.size());
    out.assign(std::max<size_t>(in.size() * 4, 4096), 0);
    int result = BZ_OK;
    size_t written = 0;
    while (result == BZ_OK)
    {
        if (written == out.size())
        {
            if (out.size() >= kMostDirectory) break;
            out.resize(out.size() * 2);
        }
        stream.next_out = reinterpret_cast<char*>(out.data() + written);
        stream.avail_out = static_cast<unsigned>(out.size() - written);
        result = BZ2_bzDecompress(&stream);
        written = out.size() - stream.avail_out;
        if (result == BZ_OK && stream.avail_in == 0 && stream.avail_out > 0) break;  // cut short
    }
    BZ2_bzDecompressEnd(&stream);
    out.resize(written);
    return result == BZ_STREAM_END;
}

// Korean names: code page 949 on Windows
std::string fromEucKr(const std::string& raw)
{
    bool ascii = true;
    for (unsigned char c : raw) ascii = ascii && c < 0x80;
    if (ascii) return raw;
#ifdef _WIN32
    const int length = MultiByteToWideChar(949, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (length <= 0) return raw;
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(949, 0, raw.data(), static_cast<int>(raw.size()), wide.data(), length);
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(std::max(bytes, 0)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), length, utf8.data(), bytes, nullptr, nullptr);
    return utf8;
#else
    iconv_t convert = iconv_open("UTF-8", "CP949");
    if (convert == reinterpret_cast<iconv_t>(-1)) return raw;
    std::string in = raw, utf8(raw.size() * 3 + 4, '\0');
    char* from = in.data();
    char* to = utf8.data();
    size_t left = in.size(), room = utf8.size();
    const size_t done = iconv(convert, &from, &left, &to, &room);
    iconv_close(convert);
    if (done == static_cast<size_t>(-1)) return raw;
    utf8.resize(utf8.size() - room);
    return utf8;
#endif
}

} // namespace

void NarFile::FileKey(const std::string& rawPath, uint8_t key[16])
{
    // a hash of the name in the way Python 2 hashes strings, then a linear congruential generator
    uint32_t seed = 0;
    for (unsigned char c : rawPath) seed = (seed * 1000003u) ^ c;
    seed ^= static_cast<uint32_t>(rawPath.size());
    for (int i = 0; i < 16; ++i)
    {
        seed = seed * 1103515245u + 12345u;
        key[i] = static_cast<uint8_t>(seed & 0xFF);
    }
}

bool NarFile::Decompress(const std::vector<uint8_t>& in, size_t size, std::vector<uint8_t>& out)
{
    out.clear();
    out.reserve(size);
    size_t at = 0;
    while (at < in.size() && out.size() < size)
    {
        const uint8_t command = in[at++];
        int operation = command >> 5;
        const int length = command & 31;
        if (operation == 0)
        {
            // length + 1 bytes as they are
            const size_t count = static_cast<size_t>(length) + 1;
            if (in.size() - at < count) return false;
            out.insert(out.end(), in.begin() + static_cast<ptrdiff_t>(at), in.begin() + static_cast<ptrdiff_t>(at + count));
            at += count;
            continue;
        }
        if (operation == 7)
        {
            if (at >= in.size()) return false;
            operation += in[at++];
        }
        if (at >= in.size()) return false;
        const size_t count = static_cast<size_t>(operation) + 2;
        const size_t distance = ((static_cast<size_t>(length) << 8) | in[at++]) + 1;
        if (distance > out.size()) return false;
        // byte by byte: the copy may overlap what it writes
        for (size_t i = 0; i < count; ++i) out.push_back(out[out.size() - distance]);
    }
    return out.size() == size;
}

bool NarFile::Load(const std::string& path)
{
    m_entries.clear();
    m_file.open(FileIO::toPath(path), std::ios::binary);
    if (!m_file)
    {
        m_error = "cannot open " + path;
        return false;
    }
    m_file.seekg(0, std::ios::end);
    m_fileSize = static_cast<uint64_t>(m_file.tellg());
    uint32_t head[2] = {}, tail[2] = {};
    m_file.seekg(0);
    m_file.read(reinterpret_cast<char*>(head), sizeof(head));
    if (m_fileSize < 16 || !m_file || head[0] != kMagic || head[1] != kVersion)
    {
        m_error = "not a Nexon archive";
        return false;
    }
    m_file.seekg(static_cast<std::streamoff>(m_fileSize - 8));
    m_file.read(reinterpret_cast<char*>(tail), sizeof(tail));
    const uint32_t directorySize = tail[0] ^ kSizeXor;
    if (!m_file || tail[1] != kMagic || directorySize == 0 || directorySize > kMostDirectory || uint64_t(directorySize) + 16 > m_fileSize)
    {
        m_error = "broken archive end";
        return false;
    }

    std::vector<uint8_t> packed(directorySize);
    m_file.seekg(static_cast<std::streamoff>(m_fileSize - 8 - directorySize));
    m_file.read(reinterpret_cast<char*>(packed.data()), directorySize);
    if (!m_file)
    {
        m_error = "cannot read the file list";
        return false;
    }
    for (size_t i = 0; i < packed.size(); ++i) packed[i] ^= kDirectoryXor[i & 15];
    std::vector<uint8_t> directory;
    if (!bunzip(packed, directory))
    {
        m_error = "the file list does not unpack";
        return false;
    }

    int32_t version = 0, count = 0;
    if (!readAt(directory, 0, version) || (version != 1 && version != 2) || !readAt(directory, 16, count) || count < 0)
    {
        m_error = "unknown file list version";
        return false;
    }
    size_t at = 20;
    for (int32_t i = 0; i < count; ++i)
    {
        uint16_t nameLength = 0;
        if (!readAt(directory, at, nameLength) || directory.size() - at < 2u + nameLength + 24u)
        {
            m_error = "broken file list";
            m_entries.clear();
            return false;
        }
        NarEntry entry;
        entry.rawPath.assign(reinterpret_cast<const char*>(directory.data() + at + 2), nameLength);
        at += 2 + nameLength;
        int32_t storedSize = 0, size = 0;
        readAt(directory, at, entry.storage);
        readAt(directory, at + 4, entry.offset);
        readAt(directory, at + 8, storedSize);
        readAt(directory, at + 12, size);
        readAt(directory, at + 16, entry.modified);
        readAt(directory, at + 20, entry.crc);
        at += 24;
        if (storedSize < 0 || size < 0 || uint64_t(entry.offset) + uint32_t(storedSize) > m_fileSize)
        {
            m_error = "a file lies outside the archive";
            m_entries.clear();
            return false;
        }
        entry.storedSize = static_cast<uint32_t>(storedSize);
        entry.size = static_cast<uint32_t>(size);
        entry.path = fromEucKr(entry.rawPath);
        for (char& c : entry.path)
            if (c == '\\') c = '/';
        m_entries.push_back(std::move(entry));
    }
    return true;
}

bool NarFile::Read(const NarEntry& entry, std::vector<uint8_t>& data) const
{
    data.clear();
    if (entry.size == 0) return true;
    std::vector<uint8_t> stored(entry.storedSize);
    m_file.clear();
    m_file.seekg(entry.offset);
    m_file.read(reinterpret_cast<char*>(stored.data()), entry.storedSize);
    if (!m_file) return false;
    if (entry.storage == 0)
    {
        data = std::move(stored);
        return data.size() == entry.size;
    }
    if (entry.storage != 1 && entry.storage != 2) return false;
    uint8_t key[16];
    FileKey(entry.rawPath, key);
    for (size_t i = 0; i < stored.size(); ++i) stored[i] ^= key[i & 15];
    if (entry.storage == 1)
    {
        data = std::move(stored);
        return data.size() == entry.size;
    }
    return Decompress(stored, entry.size, data);
}
