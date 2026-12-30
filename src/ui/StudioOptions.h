// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include "core/mdl/StudioDecompiler.h"

#include <QString>
#include <QWidget>
#include <string>
#include <vector>

// The saved decompile and compile options. The program's own panels, Explorer's context menu and the Model Viewer share them
namespace StudioOptions
{
    DecompileOptions decompile();
    // where decompiled folders go; empty is next to the model
    QString decompileFolder();
    // studiomdl's command line without the QC
    std::vector<std::string> compileFlags();

    // an INI file used in place of the user's settings; for the tests
    void setFile(const QString& path);
}

// The options as checkboxes and fields, saved as they change
class StudioOptionsPanel : public QWidget
{
    Q_OBJECT
public:
    StudioOptionsPanel(bool compile, QWidget* parent = nullptr);

signals:
    void changed();

private:
    void setupDecompile(class QVBoxLayout* layout);
    void setupCompile(class QVBoxLayout* layout);
};
