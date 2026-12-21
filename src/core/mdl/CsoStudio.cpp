// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "core/mdl/CsoStudio.h"

#include "core/mdl/StudioModel.h"
#include "utils/Bmp.h"
#include "utils/Dds.h"
#include "utils/FileIO.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace
{

// ICE, the block cipher of Matthew Kwan (public domain), at level 4: 64 rounds and a key of 32 bytes
class IceCipher
{
public:
    explicit IceCipher(const uint8_t* key)
    {
        for (int i = 0; i < kLevel; ++i)
        {
            std::array<uint16_t, 4> words;
            for (int j = 0; j < 4; ++j) words[3 - j] = static_cast<uint16_t>(key[i * 8 + j * 2] << 8 | key[i * 8 + j * 2 + 1]);
            Schedule(words, i * 8, 0);
            Schedule(words, kRounds - 8 - i * 8, 8);
        }
    }

    void Crypt(uint8_t* block, bool encrypt) const
    {
        uint32_t left = ReadBig(block), right = ReadBig(block + 4);
        for (int i = 0; i < kRounds; i += 2)
        {
            left ^= Round(right, m_keys[encrypt ? i : kRounds - 1 - i]);
            right ^= Round(left, m_keys[encrypt ? i + 1 : kRounds - 2 - i]);
        }
        WriteBig(block, right);
        WriteBig(block + 4, left);
    }

private:
    static constexpr int kLevel = 4;
    static constexpr int kRounds = kLevel * 16;
    using SubKey = std::array<uint32_t, 3>;

    static uint32_t ReadBig(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
    static void WriteBig(uint8_t* p, uint32_t v)
    {
        for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(v >> (24 - i * 8));
    }

    static uint32_t Multiply(uint32_t a, uint32_t b, uint32_t modulus)
    {
        uint32_t product = 0;
        for (; b; b >>= 1)
        {
            if (b & 1) product ^= a;
            a <<= 1;
            if (a >= 256) a ^= modulus;
        }
        return product;
    }

    using Boxes = std::array<std::array<uint32_t, 1024>, 4>;
    static const Boxes& SBoxes()
    {
        static const Boxes boxes = [] {
            constexpr uint32_t modulus[4][4] = { { 333, 313, 505, 369 }, { 379, 375, 319, 391 }, { 361, 445, 451, 397 }, { 397, 425, 395, 505 } };
            constexpr uint32_t mask[4][4] = { { 0x83, 0x85, 0x9b, 0xcd }, { 0xcc, 0xa7, 0xad, 0x41 }, { 0x4b, 0x2e, 0xd4, 0x33 }, { 0xea, 0xcb, 0x2e, 0x04 } };
            constexpr uint32_t permutation[32] = {
                0x00000001, 0x00000080, 0x00000400, 0x00002000, 0x00080000, 0x00200000, 0x01000000, 0x40000000,
                0x00000008, 0x00000020, 0x00000100, 0x00004000, 0x00010000, 0x00800000, 0x04000000, 0x20000000,
                0x00000004, 0x00000010, 0x00000200, 0x00008000, 0x00020000, 0x00400000, 0x08000000, 0x10000000,
                0x00000002, 0x00000040, 0x00000800, 0x00001000, 0x00040000, 0x00100000, 0x02000000, 0x80000000
            };
            Boxes made{};
            for (uint32_t i = 0; i < 1024; ++i)
            {
                const uint32_t column = (i >> 1) & 0xff, row = (i & 1) | ((i & 0x200) >> 8);
                for (int box = 0; box < 4; ++box)
                {
                    // the seventh power in the field
                    const uint32_t base = column ^ mask[box][row], field = modulus[box][row];
                    const uint32_t cube = Multiply(base, Multiply(base, base, field), field);
                    const uint32_t value = Multiply(base, Multiply(cube, cube, field), field) << (24 - box * 8);
                    for (int bit = 0; bit < 32; ++bit)
                        if (value >> bit & 1) made[box][i] |= permutation[bit];
                }
            }
            return made;
        }();
        return boxes;
    }

    static uint32_t Round(uint32_t p, const SubKey& key)
    {
        const Boxes& boxes = SBoxes();
        const uint32_t high = ((p >> 16) & 0x3ff) | (((p >> 14) | (p << 18)) & 0xffc00);
        const uint32_t low = (p & 0x3ff) | ((p << 2) & 0xffc00);
        uint32_t left = key[2] & (high ^ low);
        uint32_t right = left ^ low;
        left ^= high;
        left ^= key[0];
        right ^= key[1];
        return boxes[0][left >> 10] | boxes[1][left & 0x3ff] | boxes[2][right >> 10] | boxes[3][right & 0x3ff];
    }

    void Schedule(std::array<uint16_t, 4>& words, int at, int order)
    {
        constexpr int rotation[16] = { 0, 1, 2, 3, 2, 1, 3, 0, 1, 3, 2, 0, 3, 1, 0, 2 };
        for (int i = 0; i < 8; ++i)
        {
            SubKey& key = m_keys[at + i];
            key = {};
            for (int j = 0; j < 15; ++j)
                for (int k = 0; k < 4; ++k)
                {
                    uint16_t& word = words[(rotation[order + i] + k) & 3];
                    const uint32_t bit = word & 1;
                    key[j % 3] = key[j % 3] << 1 | bit;
                    word = static_cast<uint16_t>(word >> 1 | (bit ^ 1) << 15);
                }
        }
    }

    std::array<SubKey, kRounds> m_keys{};
};

// both keys lie in the 2014 engine's hw.dll, at file offsets 0x601964 and 0x601984
constexpr uint8_t kKey20[32] = { 0x32, 0xA6, 0x21, 0xE0, 0xAB, 0x6B, 0xF4, 0x2C, 0x93, 0xC6, 0xF1, 0x96, 0xFB, 0x38, 0x75, 0x68,
                                 0xBA, 0x70, 0x13, 0x86, 0xE0, 0xB3, 0x71, 0xF4, 0xE3, 0x9B, 0x07, 0x22, 0x0C, 0xFE, 0x88, 0x3A };
constexpr uint8_t kKey21[32] = { 0x22, 0x7A, 0x19, 0x6F, 0x7B, 0x86, 0x7D, 0xE0, 0x8C, 0xC6, 0xF1, 0x96, 0xFB, 0x38, 0x75, 0x68,
                                 0x88, 0x7A, 0x78, 0x86, 0x78, 0x86, 0x67, 0x70, 0xD9, 0x91, 0x07, 0x3A, 0x14, 0x74, 0xFE, 0x22 };

constexpr size_t kHeaderSize = 244;
constexpr size_t kBoneSize = 112;
constexpr size_t kSequenceSize = 176;
constexpr size_t kBodyPartSize = 76;
constexpr size_t kModelSize = 112;
constexpr size_t kTextureSize = 80;
// the version 2026 ones
constexpr size_t kIndexedModelSize = 76;
constexpr size_t kIndexedMeshSize = 44;
constexpr size_t kIndexedGroupSize = 12;
constexpr size_t kIndexedVertexSize = 48;
constexpr size_t kIndexedTextureSize = 96;
constexpr int kFormatPaletted = 0;
constexpr int kFormatBc1 = 2;
constexpr int kFormatBc7 = 8;

int32_t intAt(const std::vector<uint8_t>& file, size_t offset)
{
    int32_t value = 0;
    if (offset <= file.size() && file.size() - offset >= 4) std::memcpy(&value, file.data() + offset, 4);
    return value;
}

void putInt(std::vector<uint8_t>& file, size_t offset, size_t value)
{
    const int32_t stored = static_cast<int32_t>(value);
    std::memcpy(file.data() + offset, &stored, 4);
}

// count elements of size at offset lie in the file; negative counts and offsets never do
bool inside(const std::vector<uint8_t>& file, int64_t offset, int64_t count, size_t size)
{
    const int64_t total = static_cast<int64_t>(file.size());
    return offset >= 0 && count >= 0 && offset <= total && count <= (total - offset) / static_cast<int64_t>(size);
}

// adds zeroed room for size bytes, four aligned, and returns where
size_t grow(std::vector<uint8_t>& file, size_t size)
{
    const size_t at = (file.size() + 3) & ~size_t(3);
    file.resize(at + size);
    return at;
}

size_t append(std::vector<uint8_t>& file, const void* data, size_t size)
{
    const size_t at = grow(file, size);
    if (size) std::memcpy(file.data() + at, data, size);
    return at;
}

std::string nameAt(const std::vector<uint8_t>& file, size_t offset, size_t length)
{
    const char* start = reinterpret_cast<const char*>(file.data() + offset);
    return std::string(start, std::find(start, start + length, '\0'));
}

bool decrypt(std::vector<uint8_t>& file, int version, std::string& error)
{
    const int textures = intAt(file, 180), textureIndex = intAt(file, 184);
    if (!inside(file, textureIndex, textures, kTextureSize))
    {
        error = "The texture table lies outside the file";
        return false;
    }
    for (int i = 0; i < textures; ++i)
    {
        const size_t at = textureIndex + i * kTextureSize;
        const int64_t width = intAt(file, at + 68), height = intAt(file, at + 72), data = intAt(file, at + 76);
        if (width > 0 && height > 0 && width <= 4096 && height <= 4096 && inside(file, data, width * height + 768, 1))
            CsoStudio::Crypt(file.data() + data, static_cast<size_t>(width * height + 768), version);
    }
    const int parts = intAt(file, 204), partIndex = intAt(file, 208);
    if (!inside(file, partIndex, parts, kBodyPartSize))
    {
        error = "The body part table lies outside the file";
        return false;
    }
    for (int b = 0; b < parts; ++b)
    {
        const size_t part = partIndex + b * kBodyPartSize;
        const int models = intAt(file, part + 64), modelIndex = intAt(file, part + 72);
        if (!inside(file, modelIndex, models, kModelSize))
        {
            error = "A model table lies outside the file";
            return false;
        }
        for (int m = 0; m < models; ++m)
        {
            const size_t model = modelIndex + m * kModelSize;
            const int vertices = intAt(file, model + 80), vertexIndex = intAt(file, model + 88);
            if (inside(file, vertexIndex, vertices, 12)) CsoStudio::Crypt(file.data() + vertexIndex, vertices * size_t(12), version);
        }
    }
    putInt(file, 4, CsoStudio::kGoldSrc);
    return true;
}

// a picture as version 10 keeps one
struct Picture
{
    int width = 0, height = 0;
    std::vector<uint8_t> pixels;
    uint8_t palette[768] = {};
};

// "#256256name.dds" is a stand-in of a few pixels for models/texture/#256256name.dds
bool outsidePicture(const std::string& name, const std::filesystem::path& model, bool masked, Picture& out)
{
    if (name.empty() || name[0] != '#' || model.empty()) return false;
    std::filesystem::path folder = model.parent_path();
    for (int up = 0; up < 4; ++up, folder = folder.parent_path())
    {
        std::vector<uint8_t> file;
        if (!FileIO::readBytes(folder / "texture" / FileIO::toPath(name), file)) continue;
        uint32_t width = 0, height = 0;
        const std::vector<uint32_t> argb = DDS::decodeDdsToPixels(file, width, height);
        if (argb.empty()) return false;
        out.width = static_cast<int>(width);
        out.height = static_cast<int>(height);
        return BMP::quantize(argb.data(), out.width, out.height, masked, out.palette, out.pixels);
    }
    return false;
}

Picture readPicture(const std::vector<uint8_t>& file, size_t at, const std::filesystem::path& path)
{
    Picture picture;
    const std::string name = nameAt(file, at, 64);
    const bool masked = intAt(file, at + 64) & STUDIO_NF_MASKED;
    if (outsidePicture(name, path, masked, picture)) return picture;

    const int format = intAt(file, at + 68);
    const int64_t width = intAt(file, at + 72), height = intAt(file, at + 76), data = intAt(file, at + 84);
    const int64_t blocks = ((width + 3) / 4) * ((height + 3) / 4);
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return picture;
    picture.width = static_cast<int>(width);
    picture.height = static_cast<int>(height);
    const size_t pixels = static_cast<size_t>(width * height);
    if (format == kFormatPaletted && inside(file, data, width * height + 768, 1))
    {
        picture.pixels.assign(file.begin() + data, file.begin() + data + pixels);
        std::memcpy(picture.palette, file.data() + data + pixels, 768);
        return picture;
    }
    std::vector<uint32_t> argb(pixels, 0xff808080);  // grey for a format not known
    if (format == kFormatBc1 && inside(file, data, blocks, 8))
        DDS::decodeDXT1(file.data() + data, argb.data(), picture.width, picture.height);
    else if (format == kFormatBc7 && inside(file, data, blocks, 16))
        DDS::decodeBC7(file.data() + data, argb.data(), picture.width, picture.height);
    if (!BMP::quantize(argb.data(), picture.width, picture.height, masked, picture.palette, picture.pixels))
        picture.pixels.assign(pixels, 0);
    return picture;
}

// what a version 10 submodel is made of: places and normals told apart, each with one bone
struct Points
{
    std::vector<aiVector3D> places;
    std::vector<uint8_t> bones;
    std::map<std::array<uint32_t, 4>, int> known;

    int Add(const aiVector3D& place, int bone)
    {
        std::array<uint32_t, 4> key;
        const float values[3] = { place.x, place.y, place.z };
        std::memcpy(key.data(), values, 12);
        key[3] = static_cast<uint32_t>(bone);
        const auto [at, added] = known.emplace(key, static_cast<int>(places.size()));
        if (added)
        {
            places.push_back(place);
            bones.push_back(static_cast<uint8_t>(bone));
        }
        return at->second;
    }
};

bool convertIndexed(std::vector<uint8_t>& file, const std::filesystem::path& path, std::string& error)
{
    auto fail = [&error](const char* message) {
        error = message;
        return false;
    };
    const int numBones = intAt(file, 140), boneIndex = intAt(file, 144);
    const int numTextures = intAt(file, 180), textureIndex = intAt(file, 184);
    const int numRefs = intAt(file, 192), numFamilies = intAt(file, 196), skinIndex = intAt(file, 200);
    const int numParts = intAt(file, 204), partIndex = intAt(file, 208);
    if (!inside(file, boneIndex, numBones, kBoneSize) || numBones < 1 || numBones > 256) return fail("The bone table lies outside the file");
    if (!inside(file, textureIndex, numTextures, kIndexedTextureSize)) return fail("The texture table lies outside the file");
    if (!inside(file, partIndex, numParts, kBodyPartSize)) return fail("The body part table lies outside the file");
    if (numRefs < 0 || numFamilies < 0 || !inside(file, skinIndex, int64_t(numRefs) * numFamilies, 2)) return fail("The skin table lies outside the file");

    // vertices are stored in the rest pose, version 10 keeps them in the space of their bone
    StudioModel skeleton;
    for (int i = 0; i < numBones; ++i)
    {
        StudioBone bone;
        const size_t at = boneIndex + i * kBoneSize;
        bone.parent = intAt(file, at + 32);
        if (bone.parent >= i) return fail("A bone comes before its parent");
        std::memcpy(bone.value, file.data() + at + 64, sizeof(bone.value));
        skeleton.bones.push_back(bone);
    }
    std::vector<aiMatrix4x4> toBone = skeleton.BoneTransforms(-1, 0);
    for (aiMatrix4x4& m : toBone) m.Inverse();

    std::vector<Picture> pictures;
    for (int i = 0; i < numTextures; ++i) pictures.push_back(readPicture(file, textureIndex + i * kIndexedTextureSize, path));

    // everything from the body parts on is written anew; it goes only when nothing that stays lies past it
    size_t keep = static_cast<size_t>(partIndex);
    const int sequences = intAt(file, 164), sequenceIndex = intAt(file, 168);
    if (inside(file, sequenceIndex, sequences, kSequenceSize))
        for (int s = 0; s < sequences; ++s)
            for (size_t field : { size_t(52), size_t(64), size_t(88), size_t(92), size_t(124) })
                if (intAt(file, sequenceIndex + s * kSequenceSize + field) >= partIndex) keep = file.size();
    for (size_t field : { size_t(144), size_t(152), size_t(160), size_t(168), size_t(176), size_t(216), size_t(240) })
        if (intAt(file, field) > partIndex) keep = file.size();
    std::vector<uint8_t> out(file.begin(), file.begin() + keep);
    if (out.size() < kHeaderSize) return fail("The body part table lies in the header");

    const size_t newParts = append(out, file.data() + partIndex, numParts * kBodyPartSize);
    for (int b = 0; b < numParts; ++b)
    {
        const size_t part = partIndex + b * kBodyPartSize;
        const int numModels = intAt(file, part + 64), modelIndex = intAt(file, part + 72);
        if (!inside(file, modelIndex, numModels, kIndexedModelSize)) return fail("A model table lies outside the file");
        const size_t newModels = grow(out, numModels * kModelSize);
        putInt(out, newParts + b * kBodyPartSize + 72, newModels);
        for (int m = 0; m < numModels; ++m)
        {
            const size_t model = modelIndex + m * kIndexedModelSize;
            const int numMeshes = intAt(file, model + 68), meshIndex = intAt(file, model + 72);
            if (!inside(file, meshIndex, numMeshes, kIndexedMeshSize)) return fail("A mesh table lies outside the file");

            struct Mesh
            {
                int skinRef = 0;
                int normals = 0;
                std::vector<int16_t> commands;
            };
            std::vector<Mesh> meshes;
            Points vertices;
            std::vector<aiVector3D> normals;
            std::vector<uint8_t> normalBones;
            for (int k = 0; k < numMeshes; ++k)
            {
                const size_t mesh = meshIndex + k * kIndexedMeshSize;
                const int numVertices = intAt(file, mesh), vertexIndex = intAt(file, mesh + 4);
                const int numIndices = intAt(file, mesh + 8), indexIndex = intAt(file, mesh + 12);
                const int numGroups = intAt(file, mesh + 16), groupIndex = intAt(file, mesh + 20);
                if (!inside(file, vertexIndex, numVertices, kIndexedVertexSize) || !inside(file, indexIndex, numIndices, 4) ||
                    !inside(file, groupIndex, numGroups, kIndexedGroupSize))
                    return fail("A mesh points outside the file");
                for (int g = 0; g < numGroups; ++g)
                {
                    const size_t group = groupIndex + g * kIndexedGroupSize;
                    const int64_t first = intAt(file, group + 4), count = intAt(file, group + 8);
                    if (first < 0 || count < 0 || first + count > numIndices) return fail("A mesh points outside its indices");
                    Mesh made;
                    made.skinRef = intAt(file, group);
                    int texture = made.skinRef;
                    if (made.skinRef >= 0 && made.skinRef < numRefs && numFamilies > 0)
                    {
                        int16_t entry = 0;
                        std::memcpy(&entry, file.data() + skinIndex + made.skinRef * size_t(2), 2);
                        texture = entry;
                    }
                    const bool known = texture >= 0 && texture < numTextures;
                    const float width = known ? static_cast<float>(pictures[texture].width) : 1.0f;
                    const float height = known ? static_cast<float>(pictures[texture].height) : 1.0f;
                    Points own;  // a mesh's normals follow each other, the engine lights them mesh by mesh
                    for (int64_t i = first; i + 2 < first + count; i += 3)
                    {
                        int16_t triangle[13] = { 3 };
                        bool valid = true;
                        for (int c = 0; c < 3 && valid; ++c)
                        {
                            const int vertex = intAt(file, indexIndex + static_cast<size_t>(i + c) * 4);
                            valid = vertex >= 0 && vertex < numVertices;
                            if (!valid) break;
                            const uint8_t* raw = file.data() + vertexIndex + vertex * kIndexedVertexSize;
                            float v[8];
                            std::memcpy(v, raw, sizeof(v));
                            // the heaviest of up to four bones, as version 10 has one
                            const uint8_t* weights = raw + 36;
                            const int bone = raw[32 + (std::max_element(weights, weights + 4) - weights)];
                            valid = bone < numBones && std::all_of(v, v + 8, [](float f) { return std::isfinite(f); });
                            if (!valid) break;
                            const int place = vertices.Add(toBone[bone] * aiVector3D(v[0], v[1], v[2]), bone);
                            const int normal = static_cast<int>(normals.size()) + own.Add(aiMatrix3x3(toBone[bone]) * aiVector3D(v[3], v[4], v[5]), bone);
                            if (place > 32767 || normal > 32767) return fail("A submodel has more vertices than version 10 can number");
                            triangle[1 + c * 4] = static_cast<int16_t>(place);
                            triangle[2 + c * 4] = static_cast<int16_t>(normal);
                            triangle[3 + c * 4] = static_cast<int16_t>(std::clamp(std::round(v[6] * width), -32768.0f, 32767.0f));
                            triangle[4 + c * 4] = static_cast<int16_t>(std::clamp(std::round(v[7] * height), -32768.0f, 32767.0f));
                        }
                        if (valid) made.commands.insert(made.commands.end(), triangle, triangle + 13);
                    }
                    made.commands.push_back(0);
                    made.normals = static_cast<int>(own.places.size());
                    normals.insert(normals.end(), own.places.begin(), own.places.end());
                    normalBones.insert(normalBones.end(), own.bones.begin(), own.bones.end());
                    if (made.commands.size() > 1) meshes.push_back(std::move(made));
                }
            }

            const size_t newModel = newModels + m * kModelSize;
            std::memcpy(out.data() + newModel, file.data() + model, 64);
            std::memcpy(out.data() + newModel + 68, file.data() + model + 64, 4);  // the radius
            auto putPoints = [&out, newModel](size_t field, const std::vector<aiVector3D>& places, const std::vector<uint8_t>& bones) {
                std::vector<float> flat;
                for (const aiVector3D& p : places) flat.insert(flat.end(), { p.x, p.y, p.z });
                putInt(out, newModel + field, places.size());
                const size_t boneAt = append(out, bones.data(), bones.size());
                putInt(out, newModel + field + 4, boneAt);
                const size_t placeAt = append(out, flat.data(), flat.size() * 4);
                putInt(out, newModel + field + 8, placeAt);
            };
            putPoints(80, vertices.places, vertices.bones);
            putPoints(92, normals, normalBones);
            const size_t newMeshes = grow(out, meshes.size() * 20);
            putInt(out, newModel + 72, meshes.size());
            putInt(out, newModel + 76, newMeshes);
            for (size_t k = 0; k < meshes.size(); ++k)
            {
                const size_t commands = append(out, meshes[k].commands.data(), meshes[k].commands.size() * 2);
                const size_t at = newMeshes + k * 20;
                putInt(out, at, meshes[k].commands.size() / 13);
                putInt(out, at + 4, commands);
                putInt(out, at + 8, meshes[k].skinRef);
                putInt(out, at + 12, meshes[k].normals);
            }
        }
    }

    const size_t newTextures = grow(out, numTextures * kTextureSize);
    const size_t newSkins = append(out, file.data() + skinIndex, size_t(numRefs) * numFamilies * 2);
    const size_t textureData = grow(out, 0);
    for (int i = 0; i < numTextures; ++i)
    {
        const size_t at = newTextures + i * kTextureSize, from = textureIndex + i * kIndexedTextureSize;
        std::memcpy(out.data() + at, file.data() + from, 68);  // name and flags
        putInt(out, at + 68, pictures[i].width);
        putInt(out, at + 72, pictures[i].height);
        const size_t pixels = append(out, pictures[i].pixels.data(), pictures[i].pixels.size());
        out.insert(out.end(), pictures[i].palette, pictures[i].palette + 768);
        putInt(out, at + 76, pixels);
    }
    putInt(out, 4, CsoStudio::kGoldSrc);
    putInt(out, 184, newTextures);
    putInt(out, 188, textureData);
    putInt(out, 200, newSkins);
    putInt(out, 208, newParts);
    out.resize((out.size() + 3) & ~size_t(3));
    putInt(out, 72, out.size());
    file = std::move(out);
    return true;
}

}  // namespace

int CsoStudio::Version(const std::vector<uint8_t>& file)
{
    return file.size() >= kHeaderSize && std::memcmp(file.data(), "IDST", 4) == 0 ? intAt(file, 4) : 0;
}

void CsoStudio::Crypt(uint8_t* data, size_t size, int version, bool encrypt)
{
    static const IceCipher first(kKey20), second(kKey21);
    const IceCipher& cipher = version == kEncrypted ? first : second;
    // the engine goes by 1024 bytes and leaves a last piece that is no multiple of 8 as it is
    if (size % 1024 % 8) size -= size % 1024;
    for (size_t at = 0; at < size; at += 8) cipher.Crypt(data + at, encrypt);
}

bool CsoStudio::ToGoldSrc(std::vector<uint8_t>& file, const std::filesystem::path& path, std::string& error)
{
    const int version = Version(file);
    switch (version)
    {
    case 0: error = "Not a GoldSrc studio model (no IDST header)"; return false;
    case kGoldSrc: return true;
    case kEncrypted:
    case kEncrypted2: return decrypt(file, version, error);
    case kIndexed: return convertIndexed(file, path, error);
    default:
        error = "Unsupported studio model version " + std::to_string(version) + " (GoldSrc is 10, CSO 20, 21 and 2026)";
        return false;
    }
}
