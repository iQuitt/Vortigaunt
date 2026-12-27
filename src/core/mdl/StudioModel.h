// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once


#include <assimp/types.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// from studio.h
constexpr int STUDIO_NF_FLATSHADE = 0x0001;
constexpr int STUDIO_NF_CHROME = 0x0002;
constexpr int STUDIO_NF_FULLBRIGHT = 0x0004;
constexpr int STUDIO_NF_MIPMAPS = 0x0008;
constexpr int STUDIO_NF_ADDITIVE = 0x0020;
constexpr int STUDIO_NF_MASKED = 0x0040;

struct StudioBone
{
    std::string name;
    int parent = -1;
    float value[6] = {};  
    float scale[6] = {};  
};

struct StudioTexture
{
    std::string name;
    int flags = 0;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
    std::vector<uint8_t> palette; 
};

struct StudioTriVertex
{
    int vertex = 0;  // StudioSubModel::vertices
    int normal = 0;  // StudioSubModel::normals
    float u = 0.0f;  // 0 to 1 across the texture
    float v = 0.0f;  // 0 to 1 down the texture
};

struct StudioMesh
{
    int texture = -1;                       
    int skinRef = -1;  // index into skinFamilies
    std::vector<StudioTriVertex> triangles; 
};

struct StudioSubModel
{
    std::string name;
    std::vector<aiVector3D> vertices;  // each in the space of its bone
    std::vector<int> vertexBones;
    std::vector<aiVector3D> normals;
    std::vector<int> normalBones;
    std::vector<StudioMesh> meshes;
};

struct StudioBodyPart
{
    std::string name;
    std::vector<StudioSubModel> models;  // the first is the one shown by default
};

struct StudioAttachment
{
    std::string name;
    int bone = 0;
    aiVector3D origin;  // in the bone's space
};

// a sound, a muzzle flash, a shell: something the game does at a frame of a sequence
struct StudioEvent
{
    int frame = 0;
    int event = 0;
    std::string options;
    int type = 0;
};

struct StudioHitbox
{
    int bone = 0;
    int group = 0;
    aiVector3D min, max;
};

struct StudioBoneController
{
    int bone = 0;
    int type = 0;  // a motion flag, with 0x8000 for a wrap-around one
    float start = 0.0f;
    float end = 0.0f;
    int index = 0;  // 4 is the mouth
    int rest = 0;
};

struct StudioSequence
{
    std::string name;
    float fps = 30.0f;
    int frames = 0;
    int blends = 1;  // an aim sequence has several, from looking up to looking down
    float blendStart = 0.0f;  // the angle of the first blend, -90 (up) in a CS aim
    float blendEnd = 1.0f;    // and of the last
    int blendType = 0;        // the motion flag the blend is over, XR for an aim
    int flags = 0;            // 1: loops
    int activity = 0;
    int activityWeight = 0;
    int motionType = 0;       // the motion flags the sequence moves the model by
    aiVector3D linearMovement;
    aiVector3D boundsMin, boundsMax;
    int entryNode = 0, exitNode = 0, nodeFlags = 0;
    std::vector<StudioEvent> events;
};

// engine limits
constexpr int kStudioMaxVertices = 2048;  // per submodel, vertices and normals
constexpr int kStudioMaxAttachments = 4;  // the engine uses only the first four

class SmdParser;
struct SmdBone;

class StudioModel
{
public:
    bool Load(const std::string& path);
    bool LoadSmd(const std::string& path);
    // $body, $bodygroup, $sequence etc
    bool LoadQc(const std::string& path);
    bool AddSmd(const std::string& path, std::string& warning);
    // an animation at hand, bones by name, for a model opened from SMD files; WritePreviewQc leaves it out.
    // Returns how many of its bones the model has not
    int AddAnimation(const std::vector<SmdBone>& animated, const std::vector<std::vector<std::array<float, 6>>>& poses,
                     const std::string& sequenceName, float fps, bool loop);
    bool IsPreview() const { return m_groupFiles.empty(); }
    // a preview read from a QC, which is compiled as it is
    bool IsQcPreview() const { return IsPreview() && m_fromQc; }
    bool WritePreviewQc(const std::string& qcPath, const std::string& modelPath, std::string& error, const std::string& textureFolder = ".") const;
    // where the SMD and QC files were, to find textures in
    const std::vector<std::string>& SourceFolders() const { return m_sourceFolders; }
    static bool SmdHasTriangles(const std::string& path);
    const std::string& GetError() const { return m_error; }
    // writes the edits over the source file's layout; nameT.mdl and name01.mdl files go along
    bool Save(const std::string& path, std::string& error) const;
    const std::string& GetPath() const { return m_path; }

    // rotates the root bones by degrees about X, Y, Z; animation follows
    void Rotate(const aiVector3D& degrees);
    // moves the root bones
    void Move(const aiVector3D& offset);
    enum ScaleParts
    {
        ScaleMeshes = 1,
        ScaleHitboxes = 2,
        ScaleSequenceBoxes = 4,
        ScaleBones = 8,
        ScaleEyePosition = 16,
        ScaleAttachments = 32,
        ScaleEverything = 63
    };
    void Scale(float factor, int parts);
    // puts a picture in place of a texture; true when the UVs were pixel ones and were refitted
    bool ReplaceTexture(int index, const StudioTexture& picture);


    bool MakeDoubleSided(float thickness, bool rims, int texture, int& added, std::string& error);

    std::vector<aiMatrix4x4> BoneTransforms(int sequence, int frame, float blend = 0.0f) const;
    // box around every vertex of every submodel in every frame and blend of every sequence
    bool AnimatedBounds(aiVector3D& low, aiVector3D& high) const;
    // bones, sequences, textures, body parts and submodels without a name
    int CountUnnamed() const;
    // gives them made-up names no other part has; returns how many
    int NameUnnamed();


    std::vector<aiMatrix4x4> LocalBoneTransforms(int sequence, int frame, float blend = 0.0f,
                                                 const std::vector<std::array<float, 6>>* adjust = nullptr, float between = 0.0f) const;
    // position and angles of every bone as stored, in one blend of a sequence; sequence -1 for the rest pose
    std::vector<std::array<float, 6>> AnimationValues(int sequence, int blendIndex, int frame) const;

    static bool TransformBoneVertices(const std::string& inputPath, const std::string& outputPath, int bone,
                                      const aiMatrix4x4& transform, std::string& error);
    // adds flags to every texture of the file
    static bool AddTextureFlags(const std::string& path, int flags, std::string& error);

    std::string name;
    std::vector<StudioBone> bones;
    std::vector<StudioTexture> textures;
    std::vector<StudioBodyPart> bodyParts;
    std::vector<StudioAttachment> attachments;
    std::vector<StudioSequence> sequences;
    std::vector<StudioHitbox> hitboxes;
    std::vector<StudioBoneController> controllers;
    // for each skin family, the texture of each skin reference
    std::vector<std::vector<int>> skinFamilies;
    int fileVersion = 10;  // as the file had it; what CSO changed is turned into 10 on loading
    int flags = 0;
    aiVector3D eyePosition, boundsMin, boundsMax, clipMin, clipMax;
    bool externalTextures = false;  // in nameT.mdl

private:
    struct SequenceData
    {
        int group = 0;       // which file the animation is in
        uint32_t offset = 0;  // of the per bone offset table within it
    };

    // position and angles of every bone in one blend of a sequence at a frame
    void BoneValues(int sequence, int blendIndex, int frame, std::vector<std::array<float, 6>>& values) const;

    bool Fail(const std::string& message);
    bool ReadTextures(const std::vector<uint8_t>& file);

    std::string m_error;
    std::string m_path;
    std::vector<SequenceData> m_sequenceData;
    // per sequence, every frame's bone values, for a model read from an SMD
    std::vector<std::vector<std::vector<std::array<float, 6>>>> m_looseFrames;
    std::vector<std::string> m_sourceFolders;
    // the SMD each body part and sequence came from; empty when none did
    std::vector<std::string> m_bodyFiles, m_sequenceFiles;
    bool m_fromQc = false;
    // SMD bones to model bones by name, added when asked; returns how many were left out
    int MergeSmdBones(const SmdParser& smd, std::vector<int>& toModel, bool addMissing);
    void AddSmdSubModel(const SmdParser& smd, const std::vector<int>& toModel, StudioSubModel& sub);
    // returns how many SMD bones the model has not
    int AddSmdSequence(const SmdParser& smd, const std::string& sequenceName, float fps, bool loop);
    void UpdatePreviewBounds();
    // source file and its animation files, shared between edit copies
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> m_groupFiles;
    std::shared_ptr<const std::vector<uint8_t>> m_textureFile;  // nameT.mdl
};
