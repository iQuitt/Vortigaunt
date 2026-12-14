// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "StudioRigCheck.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace
{

// each edge of the submodel's triangles once; with welds, also vertices at one place in the rest pose, which a
// compiled model keeps apart where meshes of two textures meet
std::vector<std::pair<int, int>> EdgesOf(const StudioSubModel& sub, const std::vector<aiMatrix4x4>* rest = nullptr)
{
    std::vector<std::pair<int, int>> edges;
    const int count = static_cast<int>(sub.vertices.size());
    for (const StudioMesh& mesh : sub.meshes)
        for (size_t i = 0; i + 2 < mesh.triangles.size(); i += 3)
            for (int c = 0; c < 3; ++c)
            {
                const int a = mesh.triangles[i + c].vertex, b = mesh.triangles[i + (c + 1) % 3].vertex;
                if (a != b && a >= 0 && b >= 0 && a < count && b < count) edges.emplace_back(std::min(a, b), std::max(a, b));
            }
    if (rest)
    {
        // rounded to a hundredth of a unit, sorted: one place is a run
        std::vector<std::pair<std::array<long long, 3>, int>> places;
        for (int v = 0; v < count && v < static_cast<int>(sub.vertexBones.size()); ++v)
        {
            const int bone = sub.vertexBones[v];
            if (bone < 0 || bone >= static_cast<int>(rest->size())) continue;
            const aiVector3D at = (*rest)[bone] * sub.vertices[v];
            places.push_back({ { std::llround(at.x * 100.0), std::llround(at.y * 100.0), std::llround(at.z * 100.0) }, v });
        }
        std::sort(places.begin(), places.end());
        for (size_t i = 1; i < places.size(); ++i)
            if (places[i].first == places[i - 1].first)
                edges.emplace_back(std::min(places[i].second, places[i - 1].second), std::max(places[i].second, places[i - 1].second));
    }
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    return edges;
}

template <class T>
StudioPerVertex<T> Shaped(const StudioModel& model, T value)
{
    StudioPerVertex<T> out(model.bodyParts.size());
    for (size_t p = 0; p < model.bodyParts.size(); ++p)
        for (const StudioSubModel& sub : model.bodyParts[p].models) out[p].emplace_back(sub.vertices.size(), value);
    return out;
}

int Find(std::vector<int>& parent, int v)
{
    while (parent[v] != v) v = parent[v] = parent[parent[v]];
    return v;
}

}  // namespace

std::vector<int> CountBoneVertices(const StudioModel& model, const std::vector<int>* body)
{
    std::vector<int> counts(model.bones.size(), 0);
    for (size_t p = 0; p < model.bodyParts.size(); ++p)
        for (size_t m = 0; m < model.bodyParts[p].models.size(); ++m)
        {
            const int shown = body && p < body->size() ? (*body)[p] : 0;
            if (body && static_cast<int>(m) != std::clamp(shown, 0, static_cast<int>(model.bodyParts[p].models.size()) - 1)) continue;
            for (int bone : model.bodyParts[p].models[m].vertexBones)
                if (bone >= 0 && bone < static_cast<int>(counts.size())) counts[bone]++;
        }
    return counts;
}

std::vector<bool> BoneAndDescendants(const StudioModel& model, int bone)
{
    const int count = static_cast<int>(model.bones.size());
    std::vector<bool> under(count, false);
    if (bone < 0 || bone >= count) return under;
    for (int b = 0; b < count; ++b)
        for (int c = b, guard = 0; c >= 0 && c < count && guard <= count; c = model.bones[c].parent, ++guard)
            if (c == bone)
            {
                under[b] = true;
                break;
            }
    return under;
}

StudioPerVertex<bool> FindStrayVertices(const StudioModel& model)
{
    StudioPerVertex<bool> stray = Shaped(model, false);
    const std::vector<aiMatrix4x4> rest = model.BoneTransforms(-1, 0);
    for (size_t p = 0; p < model.bodyParts.size(); ++p)
        for (size_t m = 0; m < model.bodyParts[p].models.size(); ++m)
        {
            const StudioSubModel& sub = model.bodyParts[p].models[m];
            const int count = static_cast<int>(std::min(sub.vertices.size(), sub.vertexBones.size()));
            const std::vector<std::pair<int, int>> edges = EdgesOf(sub, &rest);
            // pieces: vertices joined by edges within one bone; shells: joined by any edge, a sleeve apart from the arm
            std::vector<int> parent(count), shell(count);
            std::iota(parent.begin(), parent.end(), 0);
            std::iota(shell.begin(), shell.end(), 0);
            std::vector<bool> touchesOther(count, false);
            for (const auto& [a, b] : edges)
            {
                if (a >= count || b >= count) continue;
                shell[Find(shell, a)] = Find(shell, b);
                if (sub.vertexBones[a] == sub.vertexBones[b])
                    parent[Find(parent, a)] = Find(parent, b);
                else
                    touchesOther[a] = touchesOther[b] = true;
            }
            std::vector<int> size(count, 0);
            std::vector<bool> pieceTouches(count, false);
            for (int v = 0; v < count; ++v)
            {
                const int root = Find(parent, v);
                size[root]++;
                if (touchesOther[v]) pieceTouches[root] = true;
            }
            // the biggest piece of each bone in each shell
            const long long bones = static_cast<long long>(model.bones.size());
            std::unordered_map<long long, int> biggest;
            auto keyOf = [&](int v) { return Find(shell, v) * bones + sub.vertexBones[v]; };
            for (int v = 0; v < count; ++v)
            {
                const int bone = sub.vertexBones[v];
                if (bone < 0 || bone >= bones || Find(parent, v) != v) continue;
                const auto [at, added] = biggest.emplace(keyOf(v), v);
                if (!added && size[v] > size[at->second]) at->second = v;
            }
            for (int v = 0; v < count; ++v)
            {
                const int bone = sub.vertexBones[v];
                if (bone < 0 || bone >= bones) continue;
                const int root = Find(parent, v);
                stray[p][m][v] = root != biggest[keyOf(v)] && pieceTouches[root];
            }
        }
    return stray;
}

StudioPerVertex<float> MeasureStretch(const StudioModel& model, int sequence)
{
    StudioPerVertex<float> stretch = Shaped(model, 0.0f);
    if (sequence < 0 || sequence >= static_cast<int>(model.sequences.size())) return stretch;
    const int bones = static_cast<int>(model.bones.size());
    const std::vector<aiMatrix4x4> rest = model.BoneTransforms(-1, 0);
    const int frames = std::clamp(model.sequences[sequence].frames, 1, 4096);
    std::vector<std::vector<aiMatrix4x4>> posed;
    posed.reserve(frames);
    for (int f = 0; f < frames; ++f) posed.push_back(model.BoneTransforms(sequence, f));

    for (size_t p = 0; p < model.bodyParts.size(); ++p)
        for (size_t m = 0; m < model.bodyParts[p].models.size(); ++m)
        {
            const StudioSubModel& sub = model.bodyParts[p].models[m];
            const int count = static_cast<int>(std::min(sub.vertices.size(), sub.vertexBones.size()));
            auto valid = [&](int v) { return v < count && sub.vertexBones[v] >= 0 && sub.vertexBones[v] < bones; };
            std::vector<float>& out = stretch[p][m];
            const std::vector<std::pair<int, int>> edges = EdgesOf(sub);
            auto restLength = [&](int a, int b) {
                return (rest[sub.vertexBones[a]] * sub.vertices[a] - rest[sub.vertexBones[b]] * sub.vertices[b]).Length();
            };
            // a short edge is measured against a typical one, so a sliver does not count a small move as a tear
            std::vector<float> lengths;
            for (const auto& [a, b] : edges)
                if (valid(a) && valid(b)) lengths.push_back(restLength(a, b));
            if (lengths.empty()) continue;
            std::nth_element(lengths.begin(), lengths.begin() + lengths.size() / 2, lengths.end());
            const float typical = std::max(lengths[lengths.size() / 2], 1e-3f);
            for (const auto& [a, b] : edges)
            {
                // one bone moves both ends alike
                if (!valid(a) || !valid(b) || sub.vertexBones[a] == sub.vertexBones[b]) continue;
                const int ba = sub.vertexBones[a], bb = sub.vertexBones[b];
                const float before = restLength(a, b), against = std::max(before, typical);
                float worst = 0.0f;
                for (const std::vector<aiMatrix4x4>& world : posed)
                    worst = std::max(worst, std::abs((world[ba] * sub.vertices[a] - world[bb] * sub.vertices[b]).Length() - before) / against);
                out[a] = std::max(out[a], worst);
                out[b] = std::max(out[b], worst);
            }
        }
    return stretch;
}
