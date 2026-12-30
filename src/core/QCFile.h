// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <atomic>
#include <string>
#include <vector>
#include <fstream>

struct QCFileSettings
{
    std::string ModelName;         
    std::string MeshName;          
    float Scale = 1.0f;           
    int Fps = 30;               
};


struct QCBody
{
    std::string Name;
    std::string SmdPath;
};

// a $bodygroup; "blank" as a path is the empty choice
struct QCBodyGroup
{
    std::string Name;
    std::vector<std::string> SmdPaths;
};

// a $controller: a bone turned or moved by the game along one axis (XR, YR, ZR, X, Y, Z)
struct QCController
{
    int Index = 0;
    std::string Bone;
    std::string Axis;
    float Start = 0.0f, End = 0.0f;
};

struct QCAttachment
{
    int Index = 0;
    std::string Bone;
    float X = 0.0f, Y = 0.0f, Z = 0.0f;
};

struct QCTextureRenderMode
{
    std::string Texture;
    std::string Mode;  // masked, additive
};

// a line of studiomdl's output as "file(line): error: text"; Vortigaunt's studiomdl writes them so
struct QCMessage
{
    std::string File;  // empty when the message names none
    int Line = 0;      // 0 when it names none
    bool IsError = false;
    std::string Text;
};

struct QCCompileResult
{
    bool Ok = false;
    std::string ModelPath;  // the .mdl the QC names, when it was written
    std::string Output;     // everything the compiler printed
    std::string Error;      // why it failed, in a sentence
    std::vector<QCMessage> Messages;
    std::vector<std::string> Converted;  // FBX, GLB, OBJ and DFF files the QC names, turned into SMDs first
};

struct QCSequence
{
    std::string Name;               
    std::string SmdPath;           
    int Fps = 30;              
};

/**
 * @brief Generates Valve QC (StudioMdl Compile) files for model compilation
 */
class QCFile
{
public:
    QCFile() = default;
    ~QCFile() = default;

    // Set QC file settings
    void SetSettings(const QCFileSettings& settings) { m_settings = settings; }

    /*
	*   @brief Add an animation sequence
    */
    void AddSequence(const std::string& name, const std::string& smdPath, int fps = 30);

    /*
	*   @brief Add a body. With none added the model has the single body named by MeshName
    */
    void AddBody(const std::string& name, const std::string& smdPath);

    /*
	*   @brief Add a $bodygroup with one choice per SMD, "blank" for none
    */
    void AddBodyGroup(const std::string& name, const std::vector<std::string>& smdPaths);

    /*
	*   @brief Add a bone controller
    */
    void AddController(int index, const std::string& bone, const std::string& axis, float start, float end);

    /*
	*   @brief Add an attachment point on a bone
    */
    void AddAttachment(int index, const std::string& bone, float x, float y, float z);

    /*
	*   @brief Set how a texture is drawn ($texrendermode): masked, additive
    */
    void AddTextureRenderMode(const std::string& texture, const std::string& mode);

    /*
	*   @brief Get number of sequences added
    */
    size_t GetSequenceCount() const { return m_sequences.size(); }

    /*
	*   @brief Write QC file to disk
    */
    bool Write(const std::string& outputPath);

    const std::string& GetError() const { return m_error; }

    /*
	*   @brief Compile a QC with studiomdl, run in the QC's own folder
	*   Only the GUI build can do this; the command line build reports that it cannot.
    */
    // `cancel` set while it runs stops studiomdl; `flags` go before the QC on its command line
    static QCCompileResult Compile(const std::string& studiomdlPath, const std::string& qcPath, const std::atomic<bool>* cancel = nullptr,
                                   const std::vector<std::string>& flags = {});

    // the file(line) error and warning lines of a compiler's output
    static std::vector<QCMessage> ParseMessages(const std::string& output);

private:
    QCFileSettings m_settings;
    std::vector<QCSequence> m_sequences;
    std::vector<QCBody> m_bodies;
    std::vector<QCBodyGroup> m_bodyGroups;
    std::vector<QCController> m_controllers;
    std::vector<QCAttachment> m_attachments;
    std::vector<QCTextureRenderMode> m_renderModes;
    std::string m_error;

};
