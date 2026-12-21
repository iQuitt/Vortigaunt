// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "core/anim/BvhReader.h"

#include "core/autorig/SkeletonMath.h"
#include "utils/FileIO.h"

#include <assimp/types.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

namespace
{

constexpr size_t kMostJoints = 512;
constexpr size_t kMostFrames = 200000;

struct Joint
{
    std::string name;
    int parent = -1;
    aiVector3D offset;
    std::vector<int> channels;  // 0..2 position x y z, 3..5 rotation x y z
};

// braces are words of their own even when written against a name
std::vector<std::string> words(const std::string& text)
{
    std::vector<std::string> out;
    std::string word;
    for (const char c : text)
    {
        if (c == '{' || c == '}')
        {
            if (!word.empty()) out.push_back(word), word.clear();
            out.emplace_back(1, c);
        }
        else if (std::isspace(static_cast<unsigned char>(c)))
        {
            if (!word.empty()) out.push_back(word), word.clear();
        }
        else
            word.push_back(c);
    }
    if (!word.empty()) out.push_back(word);
    return out;
}

int channelOf(std::string name)
{
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    static const char* names[] = { "xposition", "yposition", "zposition", "xrotation", "yrotation", "zrotation" };
    for (int i = 0; i < 6; ++i)
        if (name == names[i]) return i;
    return -1;
}

struct Parser
{
    std::vector<std::string> w;
    size_t at = 0;
    std::vector<Joint> joints;
    std::string error;

    bool more() const { return at < w.size(); }
    const std::string& next() { return w[at++]; }

    bool number(float& out)
    {
        if (!more()) return false;
        char* end = nullptr;
        const std::string& s = next();
        out = std::strtof(s.c_str(), &end);
        return end && *end == 0 && std::isfinite(out);
    }

    bool joint(int parent)
    {
        if (!more() || joints.size() >= kMostJoints) return fail("too many joints or a joint without a name");
        Joint j;
        j.name = next();
        j.parent = parent;
        if (!more() || next() != "{") return fail("no { after joint " + j.name);
        const int self = static_cast<int>(joints.size());
        joints.push_back(j);
        while (more())
        {
            const std::string word = next();
            if (word == "}") return true;
            if (word == "OFFSET")
            {
                aiVector3D& o = joints[self].offset;
                if (!number(o.x) || !number(o.y) || !number(o.z)) return fail("bad OFFSET of " + joints[self].name);
            }
            else if (word == "CHANNELS")
            {
                float count = 0;
                if (!number(count) || count < 0 || count > 6) return fail("bad CHANNELS of " + joints[self].name);
                for (int i = 0; i < static_cast<int>(count); ++i)
                {
                    const int c = more() ? channelOf(next()) : -1;
                    if (c < 0) return fail("unknown channel in " + joints[self].name);
                    joints[self].channels.push_back(c);
                }
            }
            else if (word == "JOINT")
            {
                if (!joint(self)) return false;
            }
            else if (word == "End")
            {
                // an end site only marks where the last bone ends
                if (!more() || next() != "Site" || !more() || next() != "{") return fail("bad End Site in " + joints[self].name);
                int depth = 1;
                while (more() && depth > 0)
                {
                    const std::string& s = next();
                    depth += s == "{" ? 1 : s == "}" ? -1 : 0;
                }
            }
            else
                return fail("unexpected \"" + word + "\" in " + joints[self].name);
        }
        return fail("the hierarchy ends inside " + joints[self].name);
    }

    bool fail(const std::string& why)
    {
        if (error.empty()) error = why;
        return false;
    }
};

aiMatrix4x4 axisRotation(int axis, float degrees)
{
    aiMatrix4x4 m;
    const float r = degrees * static_cast<float>(AI_MATH_PI) / 180.0f;
    if (axis == 0) aiMatrix4x4::RotationX(r, m);
    else if (axis == 1) aiMatrix4x4::RotationY(r, m);
    else aiMatrix4x4::RotationZ(r, m);
    return m;
}

// the joints' local transforms from one frame's channel values, as the file has them
std::vector<aiMatrix4x4> poseOf(const std::vector<Joint>& joints, const std::vector<float>& values)
{
    std::vector<aiMatrix4x4> locals(joints.size());
    size_t at = 0;
    for (size_t i = 0; i < joints.size(); ++i)
    {
        aiVector3D channelPosition;
        bool moved = false;
        for (const int c : joints[i].channels)
        {
            const float v = values[at++];
            if (c < 3)
            {
                channelPosition[c] = v;
                moved = true;
            }
            else
                locals[i] = locals[i] * axisRotation(c - 3, v);
        }
        // position channels place the joint instead of its offset
        const aiVector3D position = moved ? channelPosition : joints[i].offset;
        locals[i].a4 = position.x;
        locals[i].b4 = position.y;
        locals[i].c4 = position.z;
    }
    return locals;
}

std::vector<aiVector3D> placesOf(const std::vector<Joint>& joints, std::vector<aiMatrix4x4> pose)
{
    std::vector<aiVector3D> places(joints.size());
    for (size_t i = 0; i < joints.size(); ++i)
    {
        if (joints[i].parent >= 0) pose[i] = pose[joints[i].parent] * pose[i];
        places[i] = aiVector3D(pose[i].a4, pose[i].b4, pose[i].c4);
    }
    return places;
}

// the joints that tell whether a pose stands
struct Body
{
    int hips = -1, head = -1, thigh[2] = { -1, -1 }, calf[2] = { -1, -1 }, foot[2] = { -1, -1 };

    explicit Body(const std::vector<Joint>& joints)
    {
        const std::pair<const char*, int*> wanted[] = {
            { "bip01 pelvis", &hips },       { "bip01 head", &head },         { "bip01 l thigh", &thigh[0] }, { "bip01 r thigh", &thigh[1] },
            { "bip01 l calf", &calf[0] },    { "bip01 r calf", &calf[1] },    { "bip01 l foot", &foot[0] },   { "bip01 r foot", &foot[1] } };
        for (size_t i = 0; i < joints.size(); ++i)
            for (const auto& [name, joint] : wanted)
                if (*joint < 0 && autorig::CanonicalBoneName(joints[i].name) == name) *joint = static_cast<int>(i);
    }

    bool known() const
    {
        return hips >= 0 && head >= 0 && thigh[0] >= 0 && thigh[1] >= 0 && calf[0] >= 0 && calf[1] >= 0 && foot[0] >= 0 && foot[1] >= 0;
    }

    // how upright along an axis: 1 with the trunk and both legs straight along it
    float upright(const std::vector<aiVector3D>& at, int axis) const
    {
        float least = 1.0f;
        auto share = [&](float along, float length) { least = std::min(least, length > 1e-6f ? along / length : 0.0f); };
        share(at[head][axis] - at[hips][axis], (at[head] - at[hips]).Length());
        for (int s = 0; s < 2; ++s)
            share(at[thigh[s]][axis] - at[foot[s]][axis], (at[thigh[s]] - at[calf[s]]).Length() + (at[calf[s]] - at[foot[s]]).Length());
        return least;
    }
};

std::string header(const std::vector<Joint>& joints)
{
    std::string out = "version 1\nnodes\n";
    char line[512];
    for (size_t i = 0; i < joints.size(); ++i)
    {
        std::snprintf(line, sizeof(line), "%zu \"%s\" %d\n", i, joints[i].name.c_str(), joints[i].parent);
        out += line;
    }
    return out + "end\nskeleton\n";
}

void appendFrame(std::string& out, size_t time, const std::vector<aiMatrix4x4>& locals)
{
    char line[256];
    std::snprintf(line, sizeof(line), "time %zu\n", time);
    out += line;
    for (size_t i = 0; i < locals.size(); ++i)
    {
        const aiMatrix4x4& m = locals[i];
        float rx = 0, ry = 0, rz = 0;
        autorig::SmdEulerAngles(aiMatrix3x3(m), rx, ry, rz);
        std::snprintf(line, sizeof(line), "%zu %f %f %f %f %f %f\n", i, m.a4, m.b4, m.c4, rx, ry, rz);
        out += line;
    }
}

bool save(const std::string& path, const std::string& text)
{
    std::ofstream out(FileIO::toPath(path), std::ios::binary | std::ios::trunc);
    out << text;
    return out.good();
}

}  // namespace

BvhResult ConvertBvh(const std::string& path, const std::string& restSmd, const std::string& motionSmd, int mostFps)
{
    BvhResult result;
    std::string text;
    if (!FileIO::readText(path, text))
    {
        result.error = "Could not open " + path;
        return result;
    }
    Parser p;
    p.w = words(text);
    if (!p.more() || p.next() != "HIERARCHY")
    {
        result.error = "Not a BVH file (no HIERARCHY): " + path;
        return result;
    }
    while (p.more() && p.w[p.at] == "ROOT")
    {
        p.next();
        if (!p.joint(-1))
        {
            result.error = "BVH hierarchy: " + p.error;
            return result;
        }
    }
    if (p.joints.empty() || !p.more() || p.next() != "MOTION")
    {
        result.error = "BVH without joints or MOTION: " + path;
        return result;
    }
    float frameCount = 0, frameTime = 0;
    if (!p.more() || p.next() != "Frames:" || !p.number(frameCount) || !p.more() || p.next() != "Frame" || !p.more() || p.next() != "Time:" ||
        !p.number(frameTime) || frameCount < 1 || frameTime <= 0)
    {
        result.error = "BVH MOTION header is not \"Frames: n\" and \"Frame Time: t\"";
        return result;
    }
    size_t channels = 0;
    for (const Joint& j : p.joints) channels += j.channels.size();
    const size_t available = channels ? (p.w.size() - p.at) / channels : 0;
    const size_t frames = std::min({ static_cast<size_t>(frameCount), available, kMostFrames });
    if (frames == 0)
    {
        result.error = "BVH has no frame values";
        return result;
    }

    // a standing zero pose is tallest along the up axis
    const size_t n = p.joints.size();
    std::vector<aiVector3D> rest(n);
    aiVector3D lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
    for (size_t i = 0; i < n; ++i)
    {
        rest[i] = p.joints[i].offset + (p.joints[i].parent >= 0 ? rest[p.joints[i].parent] : aiVector3D());
        lo = aiVector3D(std::min(lo.x, rest[i].x), std::min(lo.y, rest[i].y), std::min(lo.z, rest[i].z));
        hi = aiVector3D(std::max(hi.x, rest[i].x), std::max(hi.y, rest[i].y), std::max(hi.z, rest[i].z));
    }
    result.sourceFps = 1.0 / frameTime;
    mostFps = std::max(mostFps, 1);
    const size_t step = result.sourceFps > mostFps * 1.1 ? std::max<size_t>(1, static_cast<size_t>(std::lround(result.sourceFps / mostFps))) : 1;
    result.fps = std::max(1, static_cast<int>(std::lround(result.sourceFps / static_cast<double>(step))));


    std::vector<std::vector<float>> values(frames, std::vector<float>(channels));
    for (size_t f = 0; f < frames; ++f)
        for (float& v : values[f])
            if (!p.number(v))
            {
                result.error = "Bad number in BVH frame " + std::to_string(f);
                return result;
            }
    // archives like the CMU conversions put a reference pose before the take: a jump the rest of the capture never makes
    auto turnBetween = [&](size_t a, size_t b) {
        double sum = 0;
        size_t count = 0, at = 0;
        for (const Joint& j : p.joints)
            for (const int c : j.channels)
            {
                if (c >= 3)
                {
                    double d = std::fmod(std::abs(values[a][at] - values[b][at]), 360.0);
                    sum += std::min(d, 360.0 - d);
                    count++;
                }
                at++;
            }
        return count ? sum / count : 0.0;
    };
    size_t first = 0;
    if (frames >= 4)
    {
        const double jump = turnBetween(0, 1), usual = std::max({ turnBetween(1, 2), turnBetween(2, 3), 0.05 });
        if (jump > 3.0 && jump > usual * 8.0) first = 1;
    }
    result.skippedPose = first == 1;

    result.turnedUp = (hi.y - lo.y) > (hi.z - lo.z);

    // some rigs (Bandai Namco) do not stand in their zero pose, every bone lies along its own X: the most upright frame of the take
    // is the rest then, turned and moved to where the take starts
    constexpr float kStands = 0.7f;
    const Body body(p.joints);
    std::vector<aiMatrix4x4> standing;
    if (body.known() && std::max(body.upright(rest, 1), body.upright(rest, 2)) < kStands)
    {
        float most[2] = { -1e30f, -1e30f };
        size_t best[2] = { first, first };
        for (size_t f = first; f < frames; ++f)
        {
            const std::vector<aiVector3D> at = placesOf(p.joints, poseOf(p.joints, values[f]));
            for (int k = 0; k < 2; ++k)
                if (const float u = body.upright(at, k + 1); u > most[k]) most[k] = u, best[k] = f;
        }
        const int axis = most[0] >= most[1] ? 1 : 2;
        if (most[axis - 1] < kStands)
        {
            result.error = "Neither the zero pose nor a frame of the BVH stands upright: " + path;
            return result;
        }
        result.turnedUp = axis == 1;
        result.restFromTake = true;
        standing = poseOf(p.joints, values[best[axis - 1]]);
        const std::vector<aiVector3D> from = placesOf(p.joints, standing), to = placesOf(p.joints, poseOf(p.joints, values[first]));
        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
        auto heading = [&](const std::vector<aiVector3D>& at) {
            const aiVector3D side = at[body.thigh[0]] - at[body.thigh[1]];
            return std::atan2(side[v], side[u]);
        };
        const aiMatrix4x4 turn = axisRotation(axis, (heading(to) - heading(from)) * 180.0f / static_cast<float>(AI_MATH_PI));
        aiVector3D move = to[body.hips] - turn * from[body.hips];
        move[axis] = 0.0f;
        aiMatrix4x4 place;
        aiMatrix4x4::Translation(move, place);
        for (size_t i = 0; i < n; ++i)
            if (p.joints[i].parent < 0) standing[i] = place * turn * standing[i];
    }
    aiMatrix4x4 up, upInverse;
    if (result.turnedUp)
    {
        aiMatrix4x4::RotationX(static_cast<float>(AI_MATH_PI) / 2.0f, up);
        upInverse = aiMatrix4x4(up).Transpose();
    }

    // the rest pose stands where the take starts, so the motion's root moves from there
    std::vector<aiMatrix4x4> locals(n);
    std::string restText = header(p.joints);
    for (size_t i = 0, at = 0; i < n; ++i)
    {
        aiVector3D position = p.joints[i].offset;
        for (const int c : p.joints[i].channels)
        {
            if (c < 3 && p.joints[i].parent < 0) position[c] = values[first][at];
            at++;
        }
        aiMatrix4x4 m;
        m.a4 = position.x;
        m.b4 = position.y;
        m.c4 = position.z;
        locals[i] = up * (standing.empty() ? m : standing[i]) * upInverse;
    }
    appendFrame(restText, 0, locals);
    restText += "end\n";

    std::string motionText = header(p.joints);
    size_t written = 0;
    for (size_t f = first; f < frames; f += step)
    {
        locals = poseOf(p.joints, values[f]);
        for (aiMatrix4x4& m : locals) m = up * m * upInverse;
        appendFrame(motionText, written++, locals);
    }
    motionText += "end\n";

    if (!save(restSmd, restText) || !save(motionSmd, motionText))
    {
        result.error = "Could not write the SMDs of " + path;
        return result;
    }
    for (const Joint& j : p.joints) result.bones.push_back(j.name);
    result.frames = static_cast<int>(written);
    result.ok = true;
    return result;
}
