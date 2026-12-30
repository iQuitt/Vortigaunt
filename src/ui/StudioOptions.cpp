// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "StudioOptions.h"
#include "UiUtils.h"

#include <QCheckBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <memory>

namespace
{
QString g_file;

std::unique_ptr<QSettings> settings()
{
    return g_file.isEmpty() ? std::make_unique<QSettings>(QStringLiteral("Vortigaunt"), QStringLiteral("VortigauntTool"))
                            : std::make_unique<QSettings>(g_file, QSettings::IniFormat);
}

const QString kTurnBack = QStringLiteral("Decompile/TurnBack"), kMirror = QStringLiteral("Decompile/Mirror"), kMeshes = QStringLiteral("Decompile/Meshes"),
              kAnimations = QStringLiteral("Decompile/Animations"), kTextures = QStringLiteral("Decompile/Textures"),
              kFolder = QStringLiteral("Decompile/Folder"), kBlend = QStringLiteral("Compile/NormalBlend"),
              kBlendAngle = QStringLiteral("Compile/NormalBlendAngle"), kGroup = QStringLiteral("Compile/SequenceGroup"),
              kGroupSize = QStringLiteral("Compile/SequenceGroupSize"), kExtra = QStringLiteral("Compile/Extra");
constexpr double kDefaultAngle = 2.0;
constexpr int kDefaultGroupSize = 512;

// studiomdl's flags without a value
const char* const kSwitches[] = { "-i", "-p", "-crop", "-f", "-r", "-n", "-h" };

QString switchKey(const char* flag)
{
    return QStringLiteral("Compile/Flag") + QLatin1String(flag);
}

QString shownCommand()
{
    QString text = QStringLiteral("studiomdl");
    for (const std::string& flag : StudioOptions::compileFlags())
    {
        const QString word = QString::fromStdString(flag);
        text += QLatin1Char(' ') + (word.contains(QLatin1Char(' ')) ? QLatin1Char('"') + word + QLatin1Char('"') : word);
    }
    return text + QStringLiteral(" model.qc");
}
}

namespace StudioOptions
{
void setFile(const QString& path)
{
    g_file = path;
}

DecompileOptions decompile()
{
    const auto saved = settings();
    DecompileOptions options;
    options.turnBack = saved->value(kTurnBack, options.turnBack).toBool();
    options.mirror = saved->value(kMirror, options.mirror).toBool();
    options.meshes = saved->value(kMeshes, options.meshes).toBool();
    options.animations = saved->value(kAnimations, options.animations).toBool();
    options.textures = saved->value(kTextures, options.textures).toBool();
    return options;
}

QString decompileFolder()
{
    return settings()->value(kFolder).toString().trimmed();
}

std::vector<std::string> compileFlags()
{
    const auto saved = settings();
    std::vector<std::string> flags;
    for (const char* flag : kSwitches)
        if (saved->value(switchKey(flag)).toBool()) flags.push_back(flag);
    if (saved->value(kBlend).toBool())
        flags.insert(flags.end(), { "-a", QString::number(saved->value(kBlendAngle, kDefaultAngle).toDouble()).toStdString() });
    if (saved->value(kGroup).toBool())
        flags.insert(flags.end(), { "-g", QString::number(saved->value(kGroupSize, kDefaultGroupSize).toInt()).toStdString() });
    for (const QString& word : QProcess::splitCommand(saved->value(kExtra).toString())) flags.push_back(word.toStdString());
    return flags;
}
}

StudioOptionsPanel::StudioOptionsPanel(bool compile, QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    if (compile) setupCompile(layout);
    else setupDecompile(layout);
    auto* note = new QLabel(compile ? tr("Saved as you change them. Explorer's right-click menu and the Model Viewer compile with them too.")
                                    : tr("Saved as you change them. Explorer's right-click menu decompiles with them too."));
    note->setWordWrap(true);
    note->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(note);
}

void StudioOptionsPanel::setupDecompile(QVBoxLayout* layout)
{
    const DecompileOptions options = StudioOptions::decompile();
    auto add = [this, layout](const QString& key, const QString& text, const QString& tip, bool on) {
        auto* box = new QCheckBox(text);
        box->setObjectName(key);
        box->setToolTip(tip);
        box->setChecked(on);
        connect(box, &QCheckBox::toggled, this, [this, key](bool checked) {
            settings()->setValue(key, checked);
            emit changed();
        });
        layout->addWidget(box);
    };
    add(kTurnBack, tr("Undo the 90 degree turn of studiomdl"),
        tr("studiomdl turns every model 90 degrees, a habit from Quake. With this on, the SMD files face the way the model was made (-Y, Blender's front view). "
           "The QC compiles to the same model either way."), options.turnBack);
    add(kMirror, tr("Mirror the model (left and right swapped)"),
        tr("Mesh, animations, attachments and hitboxes become their mirror image, so a left-handed v_ model becomes right-handed. "
           "Compile the QC to get the mirrored model. Bones keep their names, and writing on textures reads backwards."), options.mirror);
    add(kMeshes, tr("Write the reference meshes"), tr("Turned off, the QC still names these files but they are not written"), options.meshes);
    add(kAnimations, tr("Write the animations"), tr("Turned off, the QC still names these files but they are not written"), options.animations);
    add(kTextures, tr("Write the textures"), tr("Turned off, the QC still names these files but they are not written"), options.textures);

    auto* folder = new QLineEdit(QDir::toNativeSeparators(StudioOptions::decompileFolder()));
    folder->setObjectName(kFolder);
    folder->setPlaceholderText(tr("Output folder: next to the model"));
    folder->setClearButtonEnabled(true);
    auto* browse = new QPushButton(tr("Browse..."));
    connect(folder, &QLineEdit::textChanged, this, [this](const QString& text) {
        settings()->setValue(kFolder, QDir::fromNativeSeparators(text.trimmed()));
        emit changed();
    });
    connect(browse, &QPushButton::clicked, this, [this, folder]() {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Output folder"), folder->text());
        if (!path.isEmpty()) folder->setText(QDir::toNativeSeparators(path));
    });
    layout->addLayout(UiUtils::browseRow(folder, browse));
}

void StudioOptionsPanel::setupCompile(QVBoxLayout* layout)
{
    const auto saved = settings();
    auto* grid = new QGridLayout();
    layout->addLayout(grid);
    auto* command = new QLabel(shownCommand());
    command->setObjectName(QStringLiteral("command"));
    command->setTextInteractionFlags(Qt::TextSelectableByMouse);
    command->setWordWrap(true);
    auto save = [this, command](const QString& key, const QVariant& value) {
        settings()->setValue(key, value);
        command->setText(shownCommand());
        emit changed();
    };
    auto box = [this, save](const QString& key, const QString& text, const QString& tip, bool on) {
        auto* made = new QCheckBox(text);
        made->setObjectName(key);
        made->setToolTip(tip);
        made->setChecked(on);
        connect(made, &QCheckBox::toggled, this, [save, key](bool checked) { save(key, checked); });
        return made;
    };

    const struct { const char* flag; QString text, tip; } switches[] = {
        { "-i", tr("Ignore warnings"), tr("Go on when a bone has different parents in different SMD files") },
        { "-p", tr("Power of two textures"), tr("Make each side of a texture a power of two") },
        { "-crop", tr("Cut textures to their UVs"), tr("Keep only the part of a texture the model uses, as the first studiomdl did. Only Vortigaunt's studiomdl knows it") },
        { "-f", tr("Flip all triangles"), tr("Turn every face inside out, for a mesh that shows its back") },
        { "-r", tr("Mark reversed triangles"), tr("Give reversed triangles the texture ..\\white.bmp, to find them") },
        { "-n", tr("Mark bad normals"), tr("Give triangles with bad normals the texture ..\\white.bmp, to find them") },
        { "-h", tr("Print hitboxes"), tr("Write the hitboxes made to the compile output") },
    };
    int at = 0;
    for (const auto& one : switches)
    {
        const QString key = switchKey(one.flag);
        grid->addWidget(box(key, QStringLiteral("%1 (%2)").arg(one.text, QLatin1String(one.flag)), one.tip, saved->value(key).toBool()), at / 2, at % 2);
        ++at;
    }

    auto valueRow = [&](const QString& key, const QString& text, const QString& tip, QWidget* value) {
        auto* on = box(key, text, tip, saved->value(key).toBool());
        value->setEnabled(on->isChecked());
        connect(on, &QCheckBox::toggled, value, &QWidget::setEnabled);
        auto* row = new QHBoxLayout();
        row->addWidget(on);
        row->addWidget(value);
        row->addStretch();
        layout->addLayout(row);
    };
    auto* angle = new QDoubleSpinBox();
    angle->setObjectName(kBlendAngle);
    angle->setRange(0.0, 180.0);
    angle->setSuffix(QStringLiteral("°"));
    angle->setValue(saved->value(kBlendAngle, kDefaultAngle).toDouble());
    connect(angle, &QDoubleSpinBox::valueChanged, this, [save](double value) { save(kBlendAngle, value); });
    valueRow(kBlend, tr("Smooth normals closer than (-a)"), tr("Normals at one point within this angle become one. studiomdl's own is 2 degrees"), angle);
    auto* size = new QSpinBox();
    size->setObjectName(kGroupSize);
    size->setRange(16, 1023);
    size->setSuffix(QStringLiteral(" KB"));
    size->setValue(saved->value(kGroupSize, kDefaultGroupSize).toInt());
    connect(size, &QSpinBox::valueChanged, this, [save](int value) { save(kGroupSize, value); });
    valueRow(kGroup, tr("Split animations into files of (-g)"), tr("Animations over this size go to model01.mdl, model02.mdl and so on"), size);

    auto* extra = new QLineEdit(saved->value(kExtra).toString());
    extra->setObjectName(kExtra);
    extra->setPlaceholderText(tr("Other studiomdl arguments, for example %1").arg(QStringLiteral("-t new.bmp old.bmp")));
    connect(extra, &QLineEdit::textChanged, this, [save](const QString& text) { save(kExtra, text.trimmed()); });
    layout->addWidget(extra);
    layout->addWidget(command);
}
