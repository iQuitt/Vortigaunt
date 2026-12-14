// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include "core/mdl/StudioModel.h"

#include <vector>

// Checks of how a model's vertices are rigged, one value per body part, submodel and vertex

template <class T>
using StudioPerVertex = std::vector<std::vector<std::vector<T>>>;

// how many vertices each bone carries, in the submodel shown of each part (body; missing ones the first), or in
// every submodel when body is null
std::vector<int> CountBoneVertices(const StudioModel& model, const std::vector<int>* body = nullptr);

// the bone and every bone under it
std::vector<bool> BoneAndDescendants(const StudioModel& model, int bone);

// vertices on a piece of their bone cut off from the bone's biggest piece in their part of the mesh and touching
// other bones: a few vertices of the forearm left on the hand, a lone vertex of the head on the neck
StudioPerVertex<bool> FindStrayVertices(const StudioModel& model);

// how much each vertex's edges change length in any frame of a sequence, from the rest pose, in rest lengths (a
// typical edge's for shorter ones): 0 for a vertex moved rigidly with its neighbours, 1 for an edge grown double
StudioPerVertex<float> MeasureStretch(const StudioModel& model, int sequence);
