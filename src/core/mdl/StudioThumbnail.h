// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <cstdint>
#include <vector>

class StudioModel;

// the model in the first frame of its first sequence, drawn without a graphics card;
// size * size ARGB pixels on a clear ground, colours premultiplied; empty when there is nothing to draw
std::vector<uint32_t> RenderStudioThumbnail(const StudioModel& model, int size);
