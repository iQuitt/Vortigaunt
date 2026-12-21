// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

// BVH motion capture (CMU, Truebones, Bandai Namco and the like) as SMDs: a rest skeleton and a motion, Z up.

#include <string>
#include <vector>

struct BvhResult
{
    bool ok = false;
    std::string error;
    int frames = 0;      // written, after skipping
    int fps = 30;        // of the written motion
    double sourceFps = 0;
    bool turnedUp = false;  // a Y-up capture turned to Z-up
    bool skippedPose = false;  // a reference pose before the take was left out
    bool restFromTake = false;  // the zero pose does not stand: the rest is the most upright frame
    std::vector<std::string> bones;
};

// writes the zero pose (or a standing frame) to restSmd and the motion to motionSmd; captures faster than mostFps keep every n-th frame
BvhResult ConvertBvh(const std::string& path, const std::string& restSmd, const std::string& motionSmd, int mostFps = 30);
