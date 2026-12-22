// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "RetargetDialog.h"
#include "ui/UiUtils.h"
#include "SettingsDialog.h"
#include "core/QCFile.h"
#include "core/VortigauntLog.h"
#include "core/autorig/Retarget.h"
#include "core/plugins/ModelPlugin.h"
#include "ui/widgets/QcPreview.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <set>
#include <thread>

namespace
{
const QString kCharacterKey = QStringLiteral("Retarget/CharacterPath");
const QString kQcKey = QStringLiteral("Retarget/QcPath");

QSettings settings()
{
    return QSettings(QStringLiteral("Vortigaunt"), QStringLiteral("VortigauntTool"));
}

// the formats a character or a motion can be in, the plugins' included
QString modelPatterns()
{
    QString patterns = QStringLiteral("*.bvh *.fbx *.glb *.gltf *.smd *.mdl");
    for (const std::string& extension : ModelPlugin::AllExtensions())
        patterns += QStringLiteral(" *") + QString::fromStdString(extension);
    return patterns;
}
}

RetargetDialog::RetargetDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Animation Retargeting"));
    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    outer->addWidget(splitter);
    auto* leftScroll = new QScrollArea(splitter);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setMinimumWidth(420);
    auto* left = new QWidget();
    leftScroll->setWidget(left);
    auto* layout = new QVBoxLayout(left);

    auto* intro = new QLabel(tr("Plays motions on the skeleton of a reference model: each motion becomes an SMD beside the "
                                "model's QC and a sequence in it. The bones keep the model's lengths and the walk is sized by the legs. "
                                "Sources can be .bvh, .fbx, .glb, .smd, .mdl or a model a plugin reads. A .bvh capture (CMU and other "
                                "motion capture archives) carries its own skeleton, so motions that are all .bvh need no character."));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* sourceGroup = new QGroupBox(tr("Source"));
    auto* sourceForm = new QFormLayout(sourceGroup);
    m_characterEdit = new QLineEdit(QDir::toNativeSeparators(settings().value(kCharacterKey).toString()));
    m_characterEdit->setPlaceholderText(tr("The character the motions are of, with its skeleton: .fbx, .glb, .smd, .mdl or a plugin model"));
    auto* characterBrowse = new QPushButton(tr("Browse..."));
    sourceForm->addRow(tr("Character:"), UiUtils::browseRow(m_characterEdit, characterBrowse));
    m_motionList = new QListWidget();
    m_motionList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_motionList->setToolTip(tr("Left empty, the character's own animations are used. Only the motions the filter shows are retargeted."));
    auto* motionButtons = new QVBoxLayout();
    auto* addMotions = new QPushButton(tr("Add..."));
    auto* addFolder = new QPushButton(tr("Add Folder..."));
    addFolder->setToolTip(tr("Every motion file in a folder and its subfolders, such as a motion capture archive"));
    auto* removeMotions = new QPushButton(tr("Remove"));
    motionButtons->addWidget(addMotions);
    motionButtons->addWidget(addFolder);
    motionButtons->addWidget(removeMotions);
    motionButtons->addStretch();
    auto* motionRow = new QHBoxLayout();
    motionRow->addWidget(m_motionList, 1);
    motionRow->addLayout(motionButtons);
    sourceForm->addRow(tr("Motions:"), motionRow);
    auto* filterEdit = new QLineEdit();
    filterEdit->setObjectName(QStringLiteral("motionFilter"));
    filterEdit->setPlaceholderText(tr("Words of the file names to show, e.g. throw or 02_"));
    filterEdit->setClearButtonEnabled(true);
    sourceForm->addRow(tr("Filter:"), filterEdit);
    layout->addWidget(sourceGroup);

    auto* targetGroup = new QGroupBox(tr("Reference model"));
    auto* targetForm = new QFormLayout(targetGroup);
    m_qcEdit = new QLineEdit(QDir::toNativeSeparators(settings().value(kQcKey).toString()));
    m_qcEdit->setPlaceholderText(tr("The decompiled QC of the model; its first body is the skeleton"));
    auto* qcBrowse = new QPushButton(tr("Browse..."));
    targetForm->addRow(tr("QC:"), UiUtils::browseRow(m_qcEdit, qcBrowse));
    m_animsEdit = new QLineEdit();
    m_animsEdit->setPlaceholderText(tr("<QC name>_anims"));
    m_animsEdit->setToolTip(tr("The folder beside the QC the SMDs of the motions go to"));
    targetForm->addRow(tr("Animations folder:"), m_animsEdit);
    m_loopCheck = new QCheckBox(tr("Sequences loop"));
    m_loopCheck->setChecked(true);
    targetForm->addRow(m_loopCheck);
    m_inPlaceCheck = new QCheckBox(tr("Keep the motion in place"));
    m_inPlaceCheck->setToolTip(tr("Takes out how far the motion travels; the game moves the player itself. Turn it off for a death that falls away"));
    m_inPlaceCheck->setChecked(true);
    targetForm->addRow(m_inPlaceCheck);
    m_splitCheck = new QCheckBox(tr("Split into several models past %1 sequences").arg(retarget::kMaxPlayerSequences));
    m_splitCheck->setToolTip(tr("The game can only play the first %1 sequences of a player. The motions past them go to copies of the model, "
                                "named after it with _2, _3...").arg(retarget::kMaxPlayerSequences));
    m_splitCheck->setChecked(true);
    targetForm->addRow(m_splitCheck);
    layout->addWidget(targetGroup);

    m_compileGroup = new QGroupBox(tr("Compile the model"));
    m_compileGroup->setCheckable(true);
    m_compileGroup->setChecked(!SettingsDialog::getStudioMdlPath().isEmpty());
    auto* compileForm = new QFormLayout(m_compileGroup);
    m_studiomdlEdit = new QLineEdit(QDir::toNativeSeparators(SettingsDialog::getStudioMdlPath()));
    m_studiomdlEdit->setPlaceholderText(QStringLiteral("studiomdl.exe"));
    auto* studiomdlBrowse = new QPushButton(tr("Browse..."));
    compileForm->addRow(tr("studiomdl:"), UiUtils::browseRow(m_studiomdlEdit, studiomdlBrowse));
    layout->addWidget(m_compileGroup);

    m_report = new QPlainTextEdit();
    m_report->setReadOnly(true);
    m_report->setPlaceholderText(tr("What the retargeting made shows here"));
    layout->addWidget(m_report, 1);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch();
    auto* openButton = new QPushButton(tr("Open folder"));
    m_retargetButton = new QPushButton(tr("Retarget"));
    buttons->addWidget(openButton);
    buttons->addWidget(m_retargetButton);
    layout->addLayout(buttons);

    // right: preview
    m_preview = new QcPreview(splitter);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    connect(m_preview, &QcPreview::report, m_report, &QPlainTextEdit::appendPlainText);
    connect(m_preview, &QcPreview::previewRequested, this, [this]() {
        m_preview->build(m_qcEdit->text().trimmed(), m_studiomdlEdit->text().trimmed(), QString(), m_preview->current());
    });

    auto browseFile = [this](QLineEdit* edit, const QString& title, const QString& filter) {
        const QString path = QFileDialog::getOpenFileName(this, title, QFileInfo(edit->text()).absolutePath(), filter);
        if (!path.isEmpty()) edit->setText(QDir::toNativeSeparators(path));
    };
    connect(characterBrowse, &QPushButton::clicked, this, [this, browseFile]() {
        browseFile(m_characterEdit, tr("Select the character"), tr("Models (%1);;All files (*.*)").arg(modelPatterns()));
    });
    connect(addMotions, &QPushButton::clicked, this, [this]() {
        const QString from = m_motionList->count() ? QFileInfo(m_motionList->item(m_motionList->count() - 1)->text()).absolutePath()
                                                   : QFileInfo(m_characterEdit->text()).absolutePath();
        for (const QString& path : QFileDialog::getOpenFileNames(this, tr("Select the motions"), from,
                                                                 tr("Motions (%1);;All files (*.*)").arg(modelPatterns())))
            if (m_motionList->findItems(QDir::toNativeSeparators(path), Qt::MatchExactly).isEmpty())
                m_motionList->addItem(QDir::toNativeSeparators(path));
    });
    connect(addFolder, &QPushButton::clicked, this, [this, filterEdit]() {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Select a folder of motions"), QFileInfo(m_characterEdit->text()).absolutePath());
        if (folder.isEmpty()) return;
        constexpr int kMostAdded = 5000;
        QSet<QString> listed;
        for (int i = 0; i < m_motionList->count(); ++i) listed.insert(m_motionList->item(i)->text());
        int added = 0;
        QDirIterator it(folder, modelPatterns().split(QLatin1Char(' ')), QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext() && added < kMostAdded)
        {
            const QString path = QDir::toNativeSeparators(it.next());
            if (listed.contains(path)) continue;
            m_motionList->addItem(path);
            listed.insert(path);
            added++;
        }
        m_motionList->sortItems();
        filterEdit->setText(filterEdit->text());
        m_report->setPlainText(added >= kMostAdded ? tr("%1 motions added; the folder has more, add its subfolders one by one.").arg(added)
                                                   : tr("%1 motions added.").arg(added));
    });
    connect(filterEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        const QStringList wanted = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (int i = 0; i < m_motionList->count(); ++i)
        {
            QListWidgetItem* item = m_motionList->item(i);
            const QString name = QFileInfo(item->text()).fileName();
            bool shown = true;
            for (const QString& word : wanted) shown = shown && name.contains(word, Qt::CaseInsensitive);
            item->setHidden(!shown);
        }
    });
    connect(removeMotions, &QPushButton::clicked, this, [this]() { qDeleteAll(m_motionList->selectedItems()); });
    connect(qcBrowse, &QPushButton::clicked, this, [this, browseFile]() {
        browseFile(m_qcEdit, tr("Select the QC"), tr("QC files (*.qc);;All files (*.*)"));
    });
    connect(studiomdlBrowse, &QPushButton::clicked, this, [this, browseFile]() {
        browseFile(m_studiomdlEdit, tr("Select studiomdl"), tr("Programs (*.exe);;All files (*.*)"));
    });
    connect(openButton, &QPushButton::clicked, this, [this]() {
        const QFileInfo qc(m_qcEdit->text().trimmed());
        if (qc.exists()) QDesktopServices::openUrl(QUrl::fromLocalFile(qc.absolutePath()));
    });
    connect(m_retargetButton, &QPushButton::clicked, this, &RetargetDialog::onRetarget);
}

bool RetargetDialog::isBusy() const
{
    return m_busy || m_preview->isBusy();
}

void RetargetDialog::reject()
{
    if (!isBusy()) QDialog::reject();
}

void RetargetDialog::setBusy(bool busy)
{
    m_busy = busy;
    setProperty("vortigauntBusy", busy);
    m_retargetButton->setEnabled(!busy);
    m_retargetButton->setText(busy ? tr("Retargeting...") : tr("Retarget"));
}

void RetargetDialog::onRetarget()
{
    if (m_busy) return;
    const QString character = m_characterEdit->text().trimmed();
    const QString qc = m_qcEdit->text().trimmed();
    QStringList motions;
    for (int i = 0; i < m_motionList->count(); ++i)
        if (!m_motionList->item(i)->isHidden()) motions << m_motionList->item(i)->text();
    // a capture is its own character
    bool allCaptures = !motions.isEmpty();
    for (const QString& motion : motions) allCaptures = allCaptures && motion.endsWith(QStringLiteral(".bvh"), Qt::CaseInsensitive);
    if ((!allCaptures && !QFileInfo::exists(character)) || !QFileInfo::exists(qc))
    {
        m_report->setPlainText(tr("Give the character and the QC of the reference model."));
        return;
    }
    // the character's own animations
    if (motions.isEmpty()) motions << character;
    const QString body = QString::fromStdString(retarget::QcBody(qc.toStdString()));
    if (body.isEmpty() || !QFileInfo::exists(body))
    {
        m_report->setPlainText(tr("The QC has no body SMD to take the skeleton from."));
        return;
    }
    // checked first, as retargeting takes minutes and studiomdl refuses more
    std::set<std::string> planned;
    std::vector<std::string> names;
    for (const QString& motion : motions) names.push_back(retarget::SequenceName(QFileInfo(motion).completeBaseName().toStdString(), planned));
    const size_t total = retarget::SequenceCountWith(qc.toStdString(), names);
    const bool split = m_splitCheck->isChecked() && retarget::AddedSequenceRoom(qc.toStdString()) > 0;
    if (!split && total > retarget::kMaxSequences)
    {
        m_report->setPlainText(tr("The QC would have %1 sequences and a model can have %2. Split it into several models, or filter the list to the motions you need.")
                                   .arg(total).arg(retarget::kMaxSequences));
        return;
    }
    // a body bound lying down is retargeted onto one of its standing motions
    const QString pose = QString::fromStdString(retarget::QcStandingPose(qc.toStdString()));
    settings().setValue(kCharacterKey, QDir::fromNativeSeparators(character));
    settings().setValue(kQcKey, QDir::fromNativeSeparators(qc));
    QString anims = m_animsEdit->text().trimmed();
    if (anims.isEmpty()) anims = QFileInfo(qc).completeBaseName() + QStringLiteral("_anims");
    anims = QDir::fromNativeSeparators(anims);
    const QString animsFolder = QFileInfo(qc).dir().filePath(anims);
    QDir().mkpath(animsFolder);
    const bool loop = m_loopCheck->isChecked(), inPlace = m_inPlaceCheck->isChecked();
    const bool compile = m_compileGroup->isChecked();
    const QString studiomdl = m_studiomdlEdit->text().trimmed();
    if (compile && !studiomdl.isEmpty()) SettingsDialog::setStudioMdlPath(QDir::fromNativeSeparators(studiomdl));
    const QString work = QDir(QDir::tempPath()).filePath(QStringLiteral("vortigaunt_retarget"));

    m_report->setPlainText(tr("Retargeting the motions of %1 files...").arg(motions.size()));
    if (!split && total > retarget::kMaxPlayerSequences)
        m_report->appendPlainText(tr("The QC will have %1 sequences; the game can only play the first %2 on a player.")
                                      .arg(total).arg(retarget::kMaxPlayerSequences));
    setBusy(true);
    std::thread([this, character, qc, body, pose, motions, anims, animsFolder, loop, inPlace, split, compile, studiomdl, work]() {
        // report line, and English in the log
        auto report = [this](const QString& shown, const QString& logged, const QString& colour = QString()) {
            QMetaObject::invokeMethod(this, [this, shown]() { m_report->appendPlainText(shown); }, Qt::QueuedConnection);
            VortigauntLog::Vortigaunt_Printf(colour.isEmpty() ? logged : colour + logged + QStringLiteral("^7"));
        };
        int retargeted = 0;
        QString first;
        std::string error;
        const std::string characterRest =
            QFileInfo::exists(character) ? retarget::SourceSkeleton(character.toStdString(), work.toStdString(), error) : std::string();
        if (characterRest.empty() && !error.empty())
        {
            const QString line = QString::fromStdString(error);
            report(line, line, QStringLiteral("^1"));
        }
        std::set<std::string> taken;
        std::vector<std::string> unmatched;
        for (const QString& file : motions)
        {
            const bool capture = file.endsWith(QStringLiteral(".bvh"), Qt::CaseInsensitive);
            const std::string rest = capture ? retarget::SourceSkeleton(file.toStdString(), work.toStdString(), error) : characterRest;
            if (rest.empty())
            {
                const QString line = QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(), QString::fromStdString(error));
                if (capture || file == motions.front()) report(line, line, QStringLiteral("^1"));
                continue;
            }
            const std::vector<retarget::QcSequence> sequences = retarget::SourceMotions(file.toStdString(), character.toStdString(), work.toStdString(), error);
            if (sequences.empty())
            {
                const QString line = QStringLiteral("%1: %2").arg(QFileInfo(file).fileName(), QString::fromStdString(error));
                report(line, line, QStringLiteral("^1"));
            }
            for (const retarget::QcSequence& sequence : sequences)
            {
                const QString name = QString::fromStdString(retarget::SequenceName(sequence.name, taken));
                const retarget::RetargetResult r = retarget::Retarget(rest, sequence.path, pose.toStdString(),
                                                                      QDir(animsFolder).filePath(name + QStringLiteral(".smd")).toStdString(), sequence.fps, inPlace);
                if (!r.ok)
                {
                    const QString line = QStringLiteral("%1: %2").arg(name, QString::fromStdString(r.error));
                    report(line, line, QStringLiteral("^1"));
                    continue;
                }
                if (!retarget::AddSequence(qc.toStdString(), name.toStdString(), (anims + QStringLiteral("/") + name).toStdString(), r.fps,
                                           loop || sequence.loop, error, sequence.activity))
                {
                    const QString line = QStringLiteral("%1: %2").arg(name, QString::fromStdString(error));
                    report(line, line, QStringLiteral("^1"));
                    continue;
                }
                QString shown = tr("%1: %2 frames at %3 fps").arg(name).arg(r.frames).arg(r.fps);
                QString logged = QStringLiteral("%1: %2 frames at %3 fps").arg(name).arg(r.frames).arg(r.fps);
                // the same bones are named once
                if (!r.unmatched.empty() && r.unmatched != unmatched)
                {
                    unmatched = r.unmatched;
                    QStringList bones;
                    for (const std::string& bone : r.unmatched) bones << QString::fromStdString(bone);
                    shown += tr(", kept at rest: %1").arg(bones.join(QStringLiteral(", ")));
                    logged += QStringLiteral(", kept at rest: %1").arg(bones.join(QStringLiteral(", ")));
                }
                report(shown, logged);
                if (!retargeted) first = name;
                retargeted++;
            }
        }
        std::vector<std::string> qcs{ qc.toStdString() };
        if (retargeted && split)
        {
            const retarget::QcSplitResult parts = retarget::SplitQc(qc.toStdString());
            qcs = parts.qcs;
            const QString error = QString::fromStdString(parts.error);
            if (!error.isEmpty()) report(error, error, QStringLiteral("^1"));
            else if (qcs.size() > 1)
                report(tr("Split: %1 models to build, each with the model's own sequences.").arg(qcs.size()),
                       QStringLiteral("Split: %1 models to build, each with the model's own sequences.").arg(qcs.size()));
        }
        if (retargeted && compile)
        {
            for (const std::string& part : qcs)
            {
                const QString file = QFileInfo(QString::fromStdString(part)).fileName();
                report(tr("Compiling %1...").arg(file), QStringLiteral("Compiling %1...").arg(file));
                const QCCompileResult built = QCFile::Compile(studiomdl.toStdString(), part);
                const QString model = QDir::toNativeSeparators(QString::fromStdString(built.ModelPath));
                const QString error = QString::fromStdString(built.Error);
                if (built.Ok) report(tr("Model written: %1").arg(model), QStringLiteral("Model written: %1").arg(model), QStringLiteral("^2"));
                else report(tr("studiomdl failed: %1").arg(error), QStringLiteral("studiomdl failed: %1").arg(error), QStringLiteral("^1"));
            }
        }
        // the first motion may have gone to a part
        QString shownQc = qc;
        for (const std::string& part : qcs)
        {
            const std::vector<retarget::QcSequence> sequences = retarget::QcSequences(part);
            if (std::none_of(sequences.begin(), sequences.end(), [&](const retarget::QcSequence& s) { return s.name == first.toStdString(); })) continue;
            shownQc = QString::fromStdString(part);
            break;
        }
        QMetaObject::invokeMethod(this, [this, retargeted, first, shownQc, studiomdl]() {
            setBusy(false);
            m_report->appendPlainText(tr("%1 motions retargeted.").arg(retargeted));
            if (retargeted && !studiomdl.isEmpty()) m_preview->build(shownQc, studiomdl, QString(), first);
        }, Qt::QueuedConnection);
    }).detach();
}
