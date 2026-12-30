// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

// models built from SMD and QC files, to look at before compiling

#include "core/mdl/StudioModel.h"
#include "core/smd/SmdParser.h"
#include "utils/FileIO.h"
#include "utils/util.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{

std::string folderOf(const std::string& path)
{
    return FileIO::fromPath(FileIO::toPath(path).parent_path());
}

std::string stemOf(const std::string& path)
{
    return FileIO::fromPath(FileIO::toPath(path).stem());
}

// the world pose of the SMD's first frame, through a model of its bones alone
std::vector<aiMatrix4x4> firstPose(const SmdParser& smd)
{
    StudioModel skeleton;
    const auto& frames = smd.GetFrames();
    for (size_t i = 0; i < smd.GetBones().size(); ++i)
    {
        StudioBone bone;
        const int parent = smd.GetBones()[i].parentIndex;
        bone.parent = parent >= 0 && parent < static_cast<int>(smd.GetBones().size()) ? parent : -1;
        if (!frames.empty() && i < frames.front().size()) std::memcpy(bone.value, frames.front()[i].data(), sizeof(bone.value));
        skeleton.bones.push_back(bone);
    }
    return skeleton.BoneTransforms(-1, 0);
}

// QC words; quotes hold spaces, braces stand alone, // starts a comment
std::vector<std::string> qcWords(const std::string& text)
{
    std::vector<std::string> words;
    for (size_t i = 0; i < text.size();)
    {
        const char c = text[i];
        if (std::isspace(static_cast<unsigned char>(c)))
            ++i;
        else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/')
            while (i < text.size() && text[i] != '\n') ++i;
        else if (c == '/' && i + 1 < text.size() && text[i + 1] == '*')
        {
            const size_t end = text.find("*/", i + 2);
            i = end == std::string::npos ? text.size() : end + 2;
        }
        else if (c == '{' || c == '}')
        {
            words.emplace_back(1, c);
            ++i;
        }
        else if (c == '"')
        {
            const size_t end = text.find('"', i + 1);
            words.push_back(text.substr(i + 1, (end == std::string::npos ? text.size() : end) - i - 1));
            i = end == std::string::npos ? text.size() : end + 1;
        }
        else
        {
            const size_t start = i;
            while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i])) && text[i] != '{' && text[i] != '}' && text[i] != '"') ++i;
            words.push_back(text.substr(start, i - start));
        }
    }
    return words;
}

float toFloat(const std::string& word, float fallback = 0.0f)
{
    try
    {
        return std::stof(word);
    }
    catch (...)
    {
        return fallback;
    }
}

bool isNumber(const std::string& word)
{
    if (word.empty()) return false;
    char* end = nullptr;
    std::strtod(word.c_str(), &end);
    return end && *end == '\0';
}

} // namespace

int StudioModel::MergeSmdBones(const SmdParser& smd, std::vector<int>& toModel, bool addMissing)
{
    const auto& frames = smd.GetFrames();
    const std::vector<SmdBone>& smdBones = smd.GetBones();
    toModel.assign(smdBones.size(), -1);
    int missing = 0;
    for (size_t i = 0; i < smdBones.size(); ++i)
    {
        for (size_t b = 0; b < bones.size() && toModel[i] < 0; ++b)
            if (String_EqualsNoCase(bones[b].name, smdBones[i].name)) toModel[i] = static_cast<int>(b);
        if (toModel[i] >= 0) continue;
        if (!addMissing)
        {
            ++missing;
            continue;
        }
        StudioBone bone;
        bone.name = smdBones[i].name;
        const int parent = smdBones[i].parentIndex;
        bone.parent = parent >= 0 && parent < static_cast<int>(i) ? toModel[parent] : -1;
        if (!frames.empty() && i < frames.front().size()) std::memcpy(bone.value, frames.front()[i].data(), sizeof(bone.value));
        toModel[i] = static_cast<int>(bones.size());
        bones.push_back(bone);
    }
    return missing;
}

void StudioModel::AddSmdSubModel(const SmdParser& smd, const std::vector<int>& toModel, StudioSubModel& sub)
{
    std::vector<aiMatrix4x4> inverse = firstPose(smd);
    for (aiMatrix4x4& m : inverse) m.Inverse();
    for (const SmdTriangle& triangle : smd.GetTriangles())
    {
        int texture = -1;
        for (size_t t = 0; t < textures.size() && texture < 0; ++t)
            if (String_EqualsNoCase(textures[t].name, triangle.material)) texture = static_cast<int>(t);
        if (texture < 0)
        {
            texture = static_cast<int>(textures.size());
            StudioTexture named;
            named.name = triangle.material;
            textures.push_back(named);
            for (std::vector<int>& family : skinFamilies) family.push_back(texture);
            if (skinFamilies.empty()) skinFamilies.push_back({ texture });
        }
        auto mesh = std::find_if(sub.meshes.begin(), sub.meshes.end(), [texture](const StudioMesh& m) { return m.texture == texture; });
        if (mesh == sub.meshes.end())
        {
            StudioMesh made;
            made.texture = texture;
            made.skinRef = texture;
            sub.meshes.push_back(made);
            mesh = sub.meshes.end() - 1;
        }
        // studiomdl turns the corners around
        for (int k = 2; k >= 0; --k)
        {
            const SmdVertex& corner = triangle.vertices[k];
            const int own = corner.boneIndex >= 0 && corner.boneIndex < static_cast<int>(toModel.size()) ? corner.boneIndex : 0;
            const int bone = toModel.empty() ? 0 : std::max(0, toModel[own]);
            StudioTriVertex at;
            at.vertex = static_cast<int>(sub.vertices.size());
            at.normal = static_cast<int>(sub.normals.size());
            at.u = corner.u;
            at.v = 1.0f - corner.v;
            const aiVector3D position(corner.x, corner.y, corner.z), normal(corner.nx, corner.ny, corner.nz);
            sub.vertices.push_back(own < static_cast<int>(inverse.size()) ? inverse[own] * position : position);
            sub.vertexBones.push_back(bone);
            sub.normals.push_back(own < static_cast<int>(inverse.size()) ? aiMatrix3x3(inverse[own]) * normal : normal);
            sub.normalBones.push_back(bone);
            mesh->triangles.push_back(at);
        }
    }
}

int StudioModel::AddSmdSequence(const SmdParser& smd, const std::string& sequenceName, float fps, bool loop)
{
    std::vector<int> toModel;
    if (bones.empty()) MergeSmdBones(smd, toModel, true);
    return AddAnimation(smd.GetBones(), smd.GetFrames(), sequenceName, fps, loop);
}

int StudioModel::AddAnimation(const std::vector<SmdBone>& animated, const std::vector<std::vector<std::array<float, 6>>>& poses,
                              const std::string& sequenceName, float fps, bool loop)
{
    std::vector<int> toModel(animated.size(), -1);
    int missing = 0;
    for (size_t i = 0; i < animated.size(); ++i)
    {
        for (size_t b = 0; b < bones.size() && toModel[i] < 0; ++b)
            if (String_EqualsNoCase(bones[b].name, animated[i].name)) toModel[i] = static_cast<int>(b);
        missing += toModel[i] < 0;
    }
    std::vector<std::vector<std::array<float, 6>>> frames;
    for (const std::vector<std::array<float, 6>>& pose : poses)
    {
        // bones the animation leaves out stay at rest
        std::vector<std::array<float, 6>> values(bones.size());
        for (size_t b = 0; b < bones.size(); ++b) std::memcpy(values[b].data(), bones[b].value, sizeof(bones[b].value));
        for (size_t i = 0; i < toModel.size() && i < pose.size(); ++i)
            if (toModel[i] >= 0) values[toModel[i]] = pose[i];
        frames.push_back(std::move(values));
    }
    StudioSequence sequence;
    sequence.name = sequenceName;
    sequence.fps = fps;
    sequence.frames = std::max<int>(1, static_cast<int>(frames.size()));
    sequence.flags = loop ? 1 : 0;
    sequence.boundsMin = boundsMin;
    sequence.boundsMax = boundsMax;
    sequences.push_back(sequence);
    m_looseFrames.resize(sequences.size() - 1);
    m_looseFrames.push_back(std::move(frames));
    return missing;
}

void StudioModel::UpdatePreviewBounds()
{
    aiVector3D low, high;
    if (!AnimatedBounds(low, high)) return;
    boundsMin = low;
    boundsMax = high;
    for (StudioSequence& sequence : sequences)
    {
        sequence.boundsMin = low;
        sequence.boundsMax = high;
    }
}

bool StudioModel::SmdHasTriangles(const std::string& path)
{
    std::ifstream in(FileIO::toPath(path));
    std::string line;
    while (std::getline(in, line))
    {
        const size_t start = line.find_first_not_of(" \t");
        if (start != std::string::npos && line.compare(start, 9, "triangles") == 0) return std::getline(in, line) && line.find("end") != 0;
    }
    return false;
}

bool StudioModel::LoadSmd(const std::string& path)
{
    *this = StudioModel();
    m_path = path;
    name = stemOf(path);
    std::string warning;
    if (!AddSmd(path, warning))
    {
        const std::string error = warning;
        *this = StudioModel();
        return Fail(error);
    }
    // an animation alone: an empty body, as panels expect one
    if (bodyParts.empty())
    {
        bodyParts.emplace_back();
        bodyParts.back().name = "body";
        bodyParts.back().models.emplace_back();
        bodyParts.back().models.back().name = "blank";
    }
    return true;
}

bool StudioModel::AddSmd(const std::string& path, std::string& warning)
{
    warning.clear();
    if (!IsPreview())
    {
        warning = "SMD files join only a model opened from SMD or QC files";
        return false;
    }
    SmdParser smd;
    if (!smd.Parse(path))
    {
        warning = smd.GetError();
        return false;
    }
    if (std::find(m_sourceFolders.begin(), m_sourceFolders.end(), folderOf(path)) == m_sourceFolders.end()) m_sourceFolders.push_back(folderOf(path));
    // which file made each body part and sequence, for a QC to compile them
    auto rememberSequence = [this, &path]() {
        m_sequenceFiles.resize(sequences.size() - 1);
        m_sequenceFiles.push_back(path);
    };
    if (smd.GetTriangles().empty())
    {
        const int missing = AddSmdSequence(smd, stemOf(path), 30.0f, true);
        rememberSequence();
        if (missing) warning = std::to_string(missing) + " bones of " + stemOf(path) + " are not in the model and do nothing";
    }
    else
    {
        // a reference: a body part of its own, and the first one's pose to play
        std::vector<int> toModel;
        MergeSmdBones(smd, toModel, true);
        StudioBodyPart part;
        part.name = stemOf(path);
        StudioSubModel sub;
        sub.name = part.name;
        AddSmdSubModel(smd, toModel, sub);
        part.models.push_back(std::move(sub));
        bodyParts.push_back(std::move(part));
        m_bodyFiles.resize(bodyParts.size() - 1);
        m_bodyFiles.push_back(path);
        if (sequences.empty())
        {
            AddSmdSequence(smd, stemOf(path), 30.0f, true);
            rememberSequence();
        }
    }
    UpdatePreviewBounds();
    return true;
}

bool StudioModel::LoadQc(const std::string& path)
{
    *this = StudioModel();
    std::ifstream in(FileIO::toPath(path));
    if (!in) return Fail("Could not read " + path);
    std::stringstream text;
    text << in.rdbuf();
    m_path = path;
    name = stemOf(path);
    const std::vector<std::string> words = qcWords(text.str());
    const std::filesystem::path qcFolder = FileIO::toPath(path).parent_path();
    std::filesystem::path cd = qcFolder;
    auto folder = [&qcFolder](const std::string& word) {
        const std::filesystem::path given = FileIO::toPath(word);
        return given.is_absolute() ? given : qcFolder / given;
    };
    auto smdFile = [&cd](std::string word) {
        if (FileIO::toPath(word).extension().empty()) word += ".smd";
        const std::filesystem::path given = FileIO::toPath(word);
        return FileIO::fromPath(given.is_absolute() ? given : cd / given);
    };
    auto readSmd = [this](const std::string& file, SmdParser& smd) {
        if (smd.Parse(file)) return true;
        m_error = "Could not read " + file + ": " + smd.GetError();
        return false;
    };
    // attachments and hitboxes name bones that may come later
    struct Pending
    {
        std::string bone;
        std::vector<float> numbers;
        bool attachment;
    };
    std::vector<Pending> pending;
    std::vector<std::string> notes;
    std::vector<std::pair<std::string, int>> renderModes;
    auto skipBlock = [&words](size_t& i) {
        if (i + 1 >= words.size() || words[i + 1] != "{") return;
        int depth = 0;
        for (++i; i < words.size(); ++i)
        {
            if (words[i] == "{") ++depth;
            else if (words[i] == "}" && --depth == 0) return;
        }
    };

    for (size_t i = 0; i < words.size(); ++i)
    {
        const std::string word = words[i];
        auto next = [&](std::string& out) {
            if (i + 1 >= words.size()) return false;
            out = words[++i];
            return true;
        };
        if (String_EqualsNoCase(word, "$cd"))
        {
            std::string at;
            if (next(at)) cd = folder(at);
        }
        else if (String_EqualsNoCase(word, "$cdtexture"))
        {
            std::string at;
            if (next(at)) m_sourceFolders.push_back(FileIO::fromPath(folder(at)));
        }
        else if (String_EqualsNoCase(word, "$body"))
        {
            std::string partName, file;
            if (!next(partName) || !next(file)) break;
            SmdParser smd;
            if (!readSmd(smdFile(file), smd)) return false;
            std::vector<int> toModel;
            MergeSmdBones(smd, toModel, true);
            StudioBodyPart part;
            part.name = partName;
            StudioSubModel sub;
            sub.name = stemOf(file);
            AddSmdSubModel(smd, toModel, sub);
            part.models.push_back(std::move(sub));
            bodyParts.push_back(std::move(part));
            m_sourceFolders.push_back(folderOf(smdFile(file)));
        }
        else if (String_EqualsNoCase(word, "$bodygroup"))
        {
            StudioBodyPart part;
            if (!next(part.name) || i + 1 >= words.size() || words[i + 1] != "{") continue;
            for (i += 2; i < words.size() && words[i] != "}"; ++i)
            {
                if (String_EqualsNoCase(words[i], "blank"))
                {
                    part.models.emplace_back();
                    part.models.back().name = "blank";
                }
                else if (String_EqualsNoCase(words[i], "studio") && i + 1 < words.size())
                {
                    const std::string file = words[++i];
                    SmdParser smd;
                    if (!readSmd(smdFile(file), smd)) return false;
                    std::vector<int> toModel;
                    MergeSmdBones(smd, toModel, true);
                    StudioSubModel sub;
                    sub.name = stemOf(file);
                    AddSmdSubModel(smd, toModel, sub);
                    part.models.push_back(std::move(sub));
                    m_sourceFolders.push_back(folderOf(smdFile(file)));
                }
            }
            bodyParts.push_back(std::move(part));
        }
        else if (String_EqualsNoCase(word, "$sequence"))
        {
            std::string sequenceName, file;
            if (!next(sequenceName) || !next(file)) break;
            float fps = 30.0f;
            bool loop = false;
            std::vector<StudioEvent> events;
            // options run to the next $ command; extra animation files are blends, shown by the first
            for (; i + 1 < words.size() && (words[i + 1].empty() || words[i + 1].front() != '$'); ++i)
            {
                const std::string& option = words[i + 1];
                if (String_EqualsNoCase(option, "fps") && i + 2 < words.size())
                {
                    ++i;
                    fps = toFloat(words[i + 1], 30.0f);
                }
                else if (String_EqualsNoCase(option, "loop"))
                    loop = true;
                else if (option == "{")
                {
                    // { event 5001 0 "10" } or { 5001 0 "10" }
                    size_t at = i + 2;
                    if (at < words.size() && String_EqualsNoCase(words[at], "event")) ++at;
                    StudioEvent event;
                    if (at + 1 < words.size() && isNumber(words[at]) && isNumber(words[at + 1]))
                    {
                        event.event = static_cast<int>(toFloat(words[at]));
                        event.frame = static_cast<int>(toFloat(words[at + 1]));
                        at += 2;
                        if (at < words.size() && words[at] != "}") event.options = words[at++];
                        events.push_back(event);
                    }
                    while (at < words.size() && words[at] != "}") ++at;
                    i = at - 1;
                }
            }
            SmdParser smd;
            if (!readSmd(smdFile(file), smd)) return false;
            const int missing = AddSmdSequence(smd, sequenceName, fps, loop);
            sequences.back().events = events;
            if (missing) notes.push_back(std::to_string(missing) + " bones of " + sequenceName + " are not in the model");
        }
        else if (String_EqualsNoCase(word, "$attachment") || String_EqualsNoCase(word, "$hbox"))
        {
            // $attachment index bone x y z, $hbox group bone min max
            Pending made;
            made.attachment = String_EqualsNoCase(word, "$attachment");
            std::string first;
            if (!next(first) || !next(made.bone)) break;
            made.numbers.push_back(toFloat(first));
            const size_t count = made.attachment ? 3 : 6;
            for (size_t n = 0; n < count && i + 1 < words.size() && isNumber(words[i + 1]); ++n) made.numbers.push_back(toFloat(words[++i]));
            if (made.numbers.size() == count + 1) pending.push_back(made);
        }
        else if (String_EqualsNoCase(word, "$eyeposition") && i + 3 < words.size())
        {
            // turned as studiomdl does
            eyePosition = aiVector3D(-toFloat(words[i + 2]), toFloat(words[i + 1]), toFloat(words[i + 3]));
            i += 3;
        }
        else if (String_EqualsNoCase(word, "$texrendermode") && i + 2 < words.size())
        {
            const std::string texture = words[i + 1], mode = words[i + 2];
            i += 2;
            const int flag = String_EqualsNoCase(mode, "additive") ? STUDIO_NF_ADDITIVE
                             : String_EqualsNoCase(mode, "masked")   ? STUDIO_NF_MASKED
                             : String_EqualsNoCase(mode, "flatshade") ? STUDIO_NF_FLATSHADE
                             : String_EqualsNoCase(mode, "fullbright") ? STUDIO_NF_FULLBRIGHT
                             : String_EqualsNoCase(mode, "chrome")    ? STUDIO_NF_CHROME
                                                                      : 0;
            renderModes.emplace_back(texture, flag);
        }
        else if (!word.empty() && word.front() == '$')
            skipBlock(i);
    }
    if (bodyParts.empty() && sequences.empty()) return Fail("The QC names no $body, $bodygroup or $sequence");

    for (const Pending& made : pending)
    {
        int bone = -1;
        for (size_t b = 0; b < bones.size() && bone < 0; ++b)
            if (String_EqualsNoCase(bones[b].name, made.bone)) bone = static_cast<int>(b);
        if (bone < 0) continue;
        if (made.attachment)
        {
            StudioAttachment attachment;
            attachment.bone = bone;
            attachment.origin = aiVector3D(made.numbers[1], made.numbers[2], made.numbers[3]);
            attachments.push_back(attachment);
        }
        else
        {
            StudioHitbox hitbox;
            hitbox.group = static_cast<int>(made.numbers[0]);
            hitbox.bone = bone;
            hitbox.min = aiVector3D(made.numbers[1], made.numbers[2], made.numbers[3]);
            hitbox.max = aiVector3D(made.numbers[4], made.numbers[5], made.numbers[6]);
            hitboxes.push_back(hitbox);
        }
    }
    for (StudioTexture& texture : textures)
        for (const auto& [named, flag] : renderModes)
            if (String_EqualsNoCase(named, texture.name)) texture.flags |= flag;
    std::sort(m_sourceFolders.begin(), m_sourceFolders.end());
    m_sourceFolders.erase(std::unique(m_sourceFolders.begin(), m_sourceFolders.end()), m_sourceFolders.end());
    m_sourceFolders.insert(m_sourceFolders.begin(), FileIO::fromPath(qcFolder));
    m_fromQc = true;
    for (const std::string& note : notes) m_error += (m_error.empty() ? "" : "; ") + note;
    UpdatePreviewBounds();
    return true;
}

bool StudioModel::WritePreviewQc(const std::string& qcPath, const std::string& modelPath, std::string& error, const std::string& textureFolder) const
{
    if (!IsPreview() || m_fromQc)
    {
        error = "Only a model made of SMD files is written as a QC";
        return false;
    }
    const std::filesystem::path folder = FileIO::toPath(qcPath).parent_path();
    // studiomdl adds .smd itself; paths from the QC's folder
    auto smdName = [&folder](const std::string& file) {
        std::error_code failed;
        std::filesystem::path relative = std::filesystem::relative(FileIO::toPath(file), folder, failed);
        if (failed || relative.empty()) relative = FileIO::toPath(file);
        relative.replace_extension();
        std::string text = FileIO::fromPath(relative);
        std::replace(text.begin(), text.end(), '\\', '/');
        return text;
    };
    auto number = [](float value) {
        std::ostringstream out;
        out << value;
        return out.str();
    };
    std::ostringstream qc;
    qc << "// written by Vortigaunt from the SMD files shown in the Model Viewer\n";
    std::string model = modelPath;
    std::replace(model.begin(), model.end(), '\\', '/');
    qc << "$modelname \"" << model << "\"\n$cd \".\"\n$cdtexture \"" << textureFolder << "\"\n$scale 1.0\n\n";
    int bodies = 0;
    for (size_t b = 0; b < bodyParts.size() && b < m_bodyFiles.size(); ++b)
        if (!m_bodyFiles[b].empty())
        {
            qc << "$body \"" << bodyParts[b].name << "\" \"" << smdName(m_bodyFiles[b]) << "\"\n";
            ++bodies;
        }
    if (!bodies)
    {
        error = "The model has no reference SMD to be its body";
        return false;
    }
    qc << "\n";
    for (const StudioTexture& texture : textures)
    {
        const char* mode = (texture.flags & STUDIO_NF_ADDITIVE) ? "additive"
                           : (texture.flags & STUDIO_NF_MASKED) ? "masked"
                           : (texture.flags & STUDIO_NF_FLATSHADE) ? "flatshade"
                           : (texture.flags & STUDIO_NF_FULLBRIGHT) ? "fullbright"
                           : (texture.flags & STUDIO_NF_CHROME) ? "chrome"
                                                                : nullptr;
        if (mode) qc << "$texrendermode \"" << texture.name << "\" " << mode << "\n";
    }
    for (size_t s = 0; s < sequences.size() && s < m_sequenceFiles.size(); ++s)
    {
        if (m_sequenceFiles[s].empty()) continue;
        const StudioSequence& sequence = sequences[s];
        qc << "$sequence \"" << sequence.name << "\" \"" << smdName(m_sequenceFiles[s]) << "\" fps " << number(sequence.fps);
        if (sequence.flags & 1) qc << " loop";
        for (const StudioEvent& event : sequence.events)
        {
            qc << " { event " << event.event << " " << event.frame;
            if (!event.options.empty()) qc << " \"" << event.options << "\"";
            qc << " }";
        }
        qc << "\n";
    }
    std::ofstream out(FileIO::toPath(qcPath), std::ios::binary);
    out << qc.str();
    if (!out)
    {
        error = "Could not write " + qcPath;
        return false;
    }
    return true;
}
