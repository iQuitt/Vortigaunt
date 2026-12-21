// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "core/mdl/StudioThumbnail.h"

#include "core/mdl/StudioModel.h"

#include <algorithm>
#include <cmath>

namespace
{

constexpr int kSamples = 2;  // a pixel is this many squared
constexpr float kMargin = 0.04f;

struct Corner
{
    aiVector3D place;  // x right, y up, z towards the eye
    float light = 1.0f;
    float u = 0.0f, v = 0.0f;
};

struct Triangle
{
    Corner corners[3];
    const StudioTexture* texture = nullptr;
};

// muzzle flashes and trails, which hide the model and stretch its box
bool isEffect(const StudioTexture* texture)
{
    return texture && ((texture->flags & STUDIO_NF_ADDITIVE) || texture->name.compare(0, 2, "$0") == 0);
}

}  // namespace

std::vector<uint32_t> RenderStudioThumbnail(const StudioModel& model, int size)
{
    if (size <= 0 || size > 2048) return {};
    const std::vector<aiMatrix4x4> bones = model.BoneTransforms(model.sequences.empty() ? -1 : 0, 0);

    std::vector<Triangle> triangles, effects;
    for (const StudioBodyPart& part : model.bodyParts)
    {
        if (part.models.empty()) continue;
        const StudioSubModel& sub = part.models.front();
        for (const StudioMesh& mesh : sub.meshes)
        {
            const StudioTexture* texture = mesh.texture >= 0 && mesh.texture < static_cast<int>(model.textures.size()) ? &model.textures[mesh.texture] : nullptr;
            if (texture && (texture->pixels.empty() || texture->palette.size() < 768)) texture = nullptr;
            std::vector<Triangle>& into = isEffect(texture) ? effects : triangles;
            for (size_t t = 0; t + 2 < mesh.triangles.size(); t += 3)
            {
                Triangle made;
                made.texture = texture;
                for (int c = 0; c < 3; ++c)
                {
                    const StudioTriVertex& from = mesh.triangles[t + c];
                    Corner& corner = made.corners[c];
                    const aiVector3D normal = (aiMatrix3x3(bones[sub.normalBones[from.normal]]) * sub.normals[from.normal]).NormalizeSafe();
                    corner.place = bones[sub.vertexBones[from.vertex]] * sub.vertices[from.vertex];
                    // the normal waits in the light until the view is known
                    corner.light = normal.x * 0.5f + normal.y * -0.35f + normal.z * 0.6f;
                    corner.u = from.u;
                    corner.v = from.v;
                }
                into.push_back(made);
            }
        }
    }
    if (triangles.empty()) triangles.swap(effects);
    if (triangles.empty()) return {};

    aiVector3D low(1e30f, 1e30f, 1e30f), high = -low;
    for (const Triangle& triangle : triangles)
        for (const Corner& corner : triangle.corners)
            for (unsigned int axis = 0; axis < 3; ++axis)
            {
                low[axis] = std::min(low[axis], corner.place[axis]);
                high[axis] = std::max(high[axis], corner.place[axis]);
            }
    // a figure is seen from the front, +X, a little aside; a weapon or a prop across its longer side
    const aiVector3D extent = high - low;
    const bool standing = extent.z >= extent.x && extent.z >= extent.y;
    const float yaw = (standing ? 25.0f : extent.x > extent.y ? 70.0f : 20.0f) * 3.14159265f / 180.0f;
    const float pitch = 12.0f * 3.14159265f / 180.0f;
    const aiVector3D towards(std::cos(yaw) * std::cos(pitch), -std::sin(yaw) * std::cos(pitch), std::sin(pitch));
    const aiVector3D right(std::sin(yaw), std::cos(yaw), 0.0f);
    const aiVector3D up = towards ^ right;

    float left = 1e30f, bottom = 1e30f, farRight = -1e30f, top = -1e30f;
    for (Triangle& triangle : triangles)
        for (Corner& corner : triangle.corners)
        {
            const aiVector3D p = corner.place;
            corner.place = aiVector3D(p * right, p * up, p * towards);
            left = std::min(left, corner.place.x), farRight = std::max(farRight, corner.place.x);
            bottom = std::min(bottom, corner.place.y), top = std::max(top, corner.place.y);
        }
    const int wide = size * kSamples;
    const float span = std::max({ farRight - left, top - bottom, 1e-3f });
    if (!std::isfinite(span)) return {};
    const float scale = wide * (1.0f - 2.0f * kMargin) / span;
    const float shiftX = wide * 0.5f - (left + farRight) * 0.5f * scale, shiftY = wide * 0.5f + (bottom + top) * 0.5f * scale;

    std::vector<uint32_t> fine(static_cast<size_t>(wide) * wide, 0);
    std::vector<float> depth(fine.size(), -1e30f);
    for (const Triangle& triangle : triangles)
    {
        float x[3], y[3];
        for (int c = 0; c < 3; ++c)
        {
            x[c] = triangle.corners[c].place.x * scale + shiftX;
            y[c] = shiftY - triangle.corners[c].place.y * scale;
        }
        const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (!std::isfinite(area) || std::abs(area) < 1e-6f) continue;
        const int x0 = std::max(0, static_cast<int>(std::floor(std::min({ x[0], x[1], x[2] })))), x1 = std::min(wide - 1, static_cast<int>(std::ceil(std::max({ x[0], x[1], x[2] }))));
        const int y0 = std::max(0, static_cast<int>(std::floor(std::min({ y[0], y[1], y[2] })))), y1 = std::min(wide - 1, static_cast<int>(std::ceil(std::max({ y[0], y[1], y[2] }))));
        const StudioTexture* texture = triangle.texture;
        for (int py = y0; py <= y1; ++py)
            for (int px = x0; px <= x1; ++px)
            {
                const float cx = px + 0.5f, cy = py + 0.5f;
                float w[3];
                w[1] = ((cx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (cy - y[0])) / area;
                w[2] = ((x[1] - x[0]) * (cy - y[0]) - (cx - x[0]) * (y[1] - y[0])) / area;
                w[0] = 1.0f - w[1] - w[2];
                if (w[0] < 0.0f || w[1] < 0.0f || w[2] < 0.0f) continue;
                float z = 0.0f, u = 0.0f, v = 0.0f, light = 0.0f;
                for (int c = 0; c < 3; ++c)
                {
                    const Corner& corner = triangle.corners[c];
                    z += corner.place.z * w[c], u += corner.u * w[c], v += corner.v * w[c], light += corner.light * w[c];
                }
                const size_t at = static_cast<size_t>(py) * wide + px;
                if (z <= depth[at]) continue;
                uint8_t rgb[3] = { 180, 180, 180 };
                if (texture)
                {
                    const int tx = std::clamp(static_cast<int>((u - std::floor(u)) * texture->width), 0, texture->width - 1);
                    const int ty = std::clamp(static_cast<int>((v - std::floor(v)) * texture->height), 0, texture->height - 1);
                    const uint8_t index = texture->pixels[static_cast<size_t>(ty) * texture->width + tx];
                    if ((texture->flags & STUDIO_NF_MASKED) && index == 255) continue;
                    std::copy_n(texture->palette.data() + index * 3, 3, rgb);
                }
                depth[at] = z;
                const float shade = 0.7f + 0.6f * std::max(light, 0.0f);
                uint32_t colour = 0xff;
                for (uint8_t channel : rgb) colour = colour << 8 | static_cast<uint32_t>(std::min(255.0f, channel * shade));
                fine[at] = colour;
            }
    }

    if (std::all_of(fine.begin(), fine.end(), [](uint32_t sample) { return sample == 0; })) return {};

    // clear samples count as nothing, which premultiplies the colours
    std::vector<uint32_t> pixels(static_cast<size_t>(size) * size, 0);
    for (int py = 0; py < size; ++py)
        for (int px = 0; px < size; ++px)
            for (int shift = 0; shift < 32; shift += 8)
            {
                uint32_t sum = 0;
                for (int s = 0; s < kSamples * kSamples; ++s)
                    sum += fine[static_cast<size_t>(py * kSamples + s / kSamples) * wide + px * kSamples + s % kSamples] >> shift & 0xff;
                pixels[static_cast<size_t>(py) * size + px] |= sum / (kSamples * kSamples) << shift;
            }
    return pixels;
}
