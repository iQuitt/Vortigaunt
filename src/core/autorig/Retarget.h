// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

// Animation retargeting: the source's rotations on the target's bone lengths, root movement scaled by leg length.

#include <set>
#include <string>
#include <vector>

namespace retarget
{

struct RetargetResult
{
    bool ok = false;
    std::string error;
    int frames = 0;
    int fps = 30;                      // lower for long motions
    float scale = 0.0f;                // target units for a source unit
    std::vector<std::string> unmatched;  // bones of the target the source has none of
};

// a $sequence of a QC
struct QcSequence
{
    std::string name, path, activity;
    int fps = 30;
    bool loop = false;
};

// retargets an SMD motion from one rest skeleton to another, written to outPath; inPlace takes the travel from the first frame
// to the last out of it, as the game moves the player itself
RetargetResult Retarget(const std::string& sourceRest, const std::string& sourceMotion, const std::string& targetRest, const std::string& outPath,
                        int fps = 30, bool inPlace = false);

// the rest skeleton of a .smd, .bvh, .fbx, .glb, .mdl or a plugin model as an SMD, converted in workFolder; empty on error
std::string SourceSkeleton(const std::string& path, const std::string& workFolder, std::string& error);

// a file's motions as SMDs: a .smd itself, a .bvh capture, a plugin-format motion of the character, every animation of a .fbx, .glb or .mdl
std::vector<QcSequence> SourceMotions(const std::string& path, const std::string& character, const std::string& workFolder, std::string& error);

// adds or replaces "$sequence <name>" in the QC, with an optional activity and weight
bool AddSequence(const std::string& qcPath, const std::string& name, const std::string& animPath, int fps, bool loop, std::string& error,
                 const std::string& activity = {}, int weight = 1);

// the SMD of the QC's first body; empty when none
std::string QcBody(const std::string& qcPath);

// the QC's sequences
std::vector<QcSequence> QcSequences(const std::string& qcPath);

constexpr size_t kMaxSequences = 2048;       // of a model, MAXSTUDIOSEQUENCES
constexpr size_t kMaxPlayerSequences = 256;  // a player's sequence number is 8 bits in delta.lst

// how many sequences the QC has once these are added; one of the same name is replaced
size_t SequenceCountWith(const std::string& qcPath, const std::vector<std::string>& names);

// a name not in taken yet, within the 31 characters a model keeps; the end of a long one tells takes apart
std::string SequenceName(const std::string& wanted, std::set<std::string>& taken);

struct QcSplitResult
{
    std::string error;
    std::vector<std::string> qcs;  // to compile: the QC and the parts that changed
};

// how many sequences AddSequence can add to the QC before a player cannot play them; 0 when its own fill it
size_t AddedSequenceRoom(const std::string& qcPath);

// moves the added sequences a player cannot reach to <qc>_2.qc, <qc>_3.qc..., each the same model with its own sequences and a share of
// the added ones; parts already there are filled up first
QcSplitResult SplitQc(const std::string& qcPath, size_t limit = kMaxPlayerSequences);

// the pose to retarget onto: the body when it stands up along Z, else the first sequence of the same bones that does; empty when none
std::string QcStandingPose(const std::string& qcPath);

}  // namespace retarget
