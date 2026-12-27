// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "SmdParser.h"
#include <iostream>
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include "utils/FileIO.h"

namespace {
// a bone index and N numbers; a stream for each line makes long animations take seconds, so it reads only the odd ones
template <size_t N>
bool ReadNumbers(const std::string& line, int& bone, std::array<float, N>& values) {
    const char* at = line.data();
    const char* const end = at + line.size();
    auto next = [&](auto& value) {
        while (at < end && (*at == ' ' || *at == '\t')) ++at;
        const auto [stop, error] = std::from_chars(at, end, value);
        at = stop;
        return error == std::errc() && (at == end || *at == ' ' || *at == '\t') && std::isfinite(static_cast<double>(value));
    };
    bool ok = next(bone);
    for (size_t i = 0; i < N && ok; ++i) ok = next(values[i]);
    if (ok) return true;

    std::istringstream stream(line);
    stream >> bone;
    for (float& value : values) stream >> value;
    return !stream.fail();
}
}

// Trim whitespace
std::string SmdParser::Trim(const std::string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (std::string::npos == first) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, (last - first + 1));
}

bool SmdParser::Parse(const std::string& filePath) {
    m_bones.clear();
    m_triangles.clear();
    m_frames.clear();
    m_valid = false;
    m_error.clear();

    std::ifstream file(FileIO::toPath(filePath));
    if (!file.is_open()) {
        m_error = "Failed to open file: " + filePath;
        return false;
    }

    std::string line;

    if (!std::getline(file, line)) {
        m_error = "Failed to read version line";
        return false;
    }

    line = Trim(line);
    if (line != "version 1") {
        m_error = "Unsupported SMD version: " + line;
        return false;
    }

    // Parse sections
    while (std::getline(file, line)) {
        line = Trim(line);

        if (line == "nodes") {
            if (!ParseNodes(file)) {
                return false;
            }
        }
        else if (line == "skeleton") {
            if (!ParseSkeleton(file)) {
                return false;
            }
        }
        else if (line == "triangles") {
            if (!ParseTriangles(file)) {
                return false;
            }
        }
    }

    if (m_bones.empty()) {
        m_error = "No bones found in SMD file";
        return false;
    }

    m_valid = true;
    return true;
}

bool SmdParser::ParseNodes(std::ifstream& file) {
    std::string line;

    while (std::getline(file, line)) {
        line = Trim(line);

        if (line == "end") {
            return true;
        }

        // Parse: index "name" parentIndex
        SmdBone bone;

        // Find first space (after index)
        size_t firstSpace = line.find(' ');
        if (firstSpace == std::string::npos) {
            m_error = "Invalid node line: " + line;
            return false;
        }

        bone.index = std::stoi(line.substr(0, firstSpace));

        // Find quoted name
        size_t quoteStart = line.find('"', firstSpace);
        size_t quoteEnd = line.find('"', quoteStart + 1);
        if (quoteStart == std::string::npos || quoteEnd == std::string::npos) {
            m_error = "Invalid node name in line: " + line;
            return false;
        }

        bone.name = line.substr(quoteStart + 1, quoteEnd - quoteStart - 1);

        // Parse parent index after closing quote
        std::string remainder = Trim(line.substr(quoteEnd + 1));
        bone.parentIndex = std::stoi(remainder);

        // Initialize transform to zero (will be set in skeleton section)
        bone.posX = bone.posY = bone.posZ = 0.0f;
        bone.rotX = bone.rotY = bone.rotZ = 0.0f;

        m_bones.push_back(bone);
    }

    m_error = "Unexpected end of file in nodes section";
    return false;
}

bool SmdParser::ParseSkeleton(std::ifstream& file) {
    std::string line;
    bool inTimeBlock = false;

    while (std::getline(file, line)) {
        line = Trim(line);

        if (line == "end") {
            return true;
        }

        // Check for time marker
        if (line.substr(0, 4) == "time") {
            inTimeBlock = true;
            m_frames.push_back(m_frames.empty() ? std::vector<std::array<float, 6>>(m_bones.size(), std::array<float, 6>{}) : m_frames.back());
            continue;
        }

        if (!inTimeBlock) {
            continue;
        }

        // Parse: boneIndex posX posY posZ rotX rotY rotZ
        int boneIndex;
        std::array<float, 6> pose;
        if (!ReadNumbers(line, boneIndex, pose)) {
            m_error = "Invalid skeleton line: " + line;
            return false;
        }

        if (boneIndex >= 0 && boneIndex < static_cast<int>(m_bones.size())) {
            SmdBone& bone = m_bones[boneIndex];
            bone.posX = pose[0], bone.posY = pose[1], bone.posZ = pose[2];
            bone.rotX = pose[3], bone.rotY = pose[4], bone.rotZ = pose[5];
            m_frames.back()[boneIndex] = pose;
        }

    }

    m_error = "Unexpected end of file in skeleton section";
    return false;
}

bool SmdParser::ParseTriangles(std::ifstream& file) {
    std::string line;

    while (std::getline(file, line)) {
        line = Trim(line);

        if (line == "end") {
            return true;
        }

        // First line is material name
        SmdTriangle tri;
        tri.material = line;

        // Read 3 vertices
        for (int i = 0; i < 3; i++) {
            if (!std::getline(file, line)) {
                m_error = "Unexpected end of file reading triangle vertex";
                return false;
            }

            line = Trim(line);

            // Parse: boneIndex x y z nx ny nz u v
            SmdVertex& vertex = tri.vertices[i];
            std::array<float, 8> v;
            if (!ReadNumbers(line, vertex.boneIndex, v)) {
                m_error = "Invalid vertex line: " + line;
                return false;
            }
            vertex.x = v[0], vertex.y = v[1], vertex.z = v[2];
            vertex.nx = v[3], vertex.ny = v[4], vertex.nz = v[5];
            vertex.u = v[6], vertex.v = v[7];
        }

        m_triangles.push_back(tri);
    }

    m_error = "Unexpected end of file in triangles section";
    return false;
}

int SmdParser::FindBoneIndex(const std::string& name) const {
    for (const auto& bone : m_bones) {
        if (bone.name == name) {
            return bone.index;
        }
    }
    return -1;
}



const SmdBone* SmdParser::GetBone(int index) const {
    if (index >= 0 && index < static_cast<int>(m_bones.size())) {
        return &m_bones[index];
    }
    return nullptr;
}
