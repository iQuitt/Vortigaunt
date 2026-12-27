// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "HudSpriteDialog.h"
#include "ui/UiUtils.h"
#include "SettingsDialog.h"
#include "core/SpriteLoader.h"
#include "core/VortigauntLog.h"
#include "core/converters/WeaponModelConverter.h"
#include "core/mdl/StudioModel.h"
#include "ui/widgets/HudSheetBoard.h"
#include "ui/widgets/StudioModelView.h"
#include "utils/ImageUtils.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>

namespace
{
// off-screen render size
constexpr int kRenderWidth = 1600;
constexpr int kRenderHeight = 640;
// camera angles
struct Look
{
    const char* name;
    float yaw, pitch;
};
const Look kLooks[] = { { QT_TRANSLATE_NOOP("HudSpriteDialog", "Side"), 90.0f, 0.0f },
                        { QT_TRANSLATE_NOOP("HudSpriteDialog", "Front"), 0.0f, 0.0f },
                        { QT_TRANSLATE_NOOP("HudSpriteDialog", "Top"), 90.0f, 89.0f } };

QDoubleSpinBox* angleSpin()
{
    auto* spin = new QDoubleSpinBox();
    spin->setRange(-180.0, 180.0);
    spin->setSingleStep(5.0);
    spin->setDecimals(1);
    spin->setSuffix(QStringLiteral("°"));
    spin->setWrapping(true);
    return spin;
}

// spin box with a synced slider
QHBoxLayout* angleRow(QDoubleSpinBox* spin)
{
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(-180, 180);
    slider->setPageStep(15);
    QObject::connect(slider, &QSlider::valueChanged, spin, [spin](int value) { spin->setValue(value); });
    QObject::connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), slider, [slider](double value) {
        const QSignalBlocker block(slider);
        slider->setValue(static_cast<int>(std::lround(value)));
    });
    auto* row = new QHBoxLayout();
    row->addWidget(slider, 1);
    row->addWidget(spin);
    return row;
}

// a cell at 2x
QPixmap shown(const QImage& cell)
{
    return QPixmap::fromImage(cell.scaled(cell.size() * 2, Qt::KeepAspectRatio, Qt::FastTransformation));
}
}

HudSpriteDialog::HudSpriteDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("HUD Sprite"));
    auto* outer = new QHBoxLayout(this);
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    outer->addWidget(splitter);

    // left: settings, scrollable
    auto* leftScroll = new QScrollArea(splitter);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    auto* left = new QWidget();
    leftScroll->setWidget(left);
    auto* layout = new QVBoxLayout(left);

    auto* modelGroup = new QGroupBox(tr("Model"));
    auto* modelForm = new QFormLayout(modelGroup);
    m_modelEdit = new QLineEdit();
    m_modelEdit->setObjectName(QStringLiteral("model"));
    m_modelEdit->setPlaceholderText(tr("Any model; for a weapon, its w_ or p_ model shows it whole"));
    auto* modelBrowse = new QPushButton(tr("Browse..."));
    modelForm->addRow(tr("Model:"), UiUtils::browseRow(m_modelEdit, modelBrowse));
    m_handsCheck = new QCheckBox(tr("Hide the hands"));
    m_handsCheck->setObjectName(QStringLiteral("hands"));
    m_handsCheck->setToolTip(tr("Leaves a v_ model's hands out of the icon"));
    m_handsCheck->setEnabled(false);
    modelForm->addRow(m_handsCheck);
    m_pictureEdit = new QLineEdit();
    m_pictureEdit->setObjectName(QStringLiteral("picture"));
    m_pictureEdit->setPlaceholderText(tr("Optional: made from the model"));
    m_pictureEdit->setToolTip(tr("A drawn kill icon used instead of the model's: black or clear is empty; it is made grey and fitted in "
                                 "the box as it is drawn, made smaller only when it is larger"));
    auto* pictureBrowse = new QPushButton(tr("Browse..."));
    modelForm->addRow(tr("Kill icon picture:"), UiUtils::browseRow(m_pictureEdit, pictureBrowse));
    layout->addWidget(modelGroup);
    layout->addStretch(1);

    auto* turnGroup = new QGroupBox(tr("Turn"));
    auto* turnForm = new QFormLayout(turnGroup);
    m_viewCombo = new QComboBox();
    for (const Look& view : kLooks) m_viewCombo->addItem(tr(view.name));
    m_viewCombo->setToolTip(tr("Where the model is seen from; on opening, the one it shows the most of. A w_ model lies on its side, "
                               "and is seen from the top"));
    turnForm->addRow(tr("Seen from:"), m_viewCombo);
    m_turnSpin = angleSpin();
    m_turnSpin->setToolTip(tr("About the up axis: 0 and 180 show the two sides"));
    turnForm->addRow(tr("Turn:"), angleRow(m_turnSpin));
    m_tiltSpin = angleSpin();
    turnForm->addRow(tr("Tilt:"), angleRow(m_tiltSpin));
    m_rollSpin = angleSpin();
    turnForm->addRow(tr("Roll:"), angleRow(m_rollSpin));
    m_levelCheck = new QCheckBox(tr("Lay it level"));
    m_levelCheck->setChecked(true);
    m_levelCheck->setToolTip(tr("Turns the picture so the weapon's length lies along the cell, as a w_ model lying askew on the floor "
                                "does not"));
    turnForm->addRow(m_levelCheck);
    m_mirrorCheck = new QCheckBox(tr("Mirror"));
    m_mirrorCheck->setToolTip(tr("The game's icons have the muzzle on the left; on opening, a model is mirrored when its muzzle is "
                                 "on the right"));
    turnForm->addRow(m_mirrorCheck);
    layout->addWidget(turnGroup);
    layout->addStretch(1);

    auto* lookGroup = new QGroupBox(tr("Look"));
    auto* lookForm = new QFormLayout(lookGroup);
    m_lookForm = lookForm;
    m_labelCombo = new QComboBox();
    m_labelCombo->setEditable(true);
    m_labelCombo->addItems({ QStringLiteral("PRIMARY"), QStringLiteral("SECONDARY"), QStringLiteral("MELEE"), QStringLiteral("GRENADE"), QStringLiteral("EQUIPMENT") });
    m_labelCombo->setToolTip(tr("The slot's name written under the weapon"));
    lookForm->addRow(tr("Name:"), m_labelCombo);
    m_brightnessSpin = new QSpinBox();
    m_brightnessSpin->setRange(-100, 100);
    m_brightnessSpin->setSingleStep(5);
    lookForm->addRow(tr("Brightness:"), m_brightnessSpin);
    m_contrastSpin = new QDoubleSpinBox();
    m_contrastSpin->setRange(0.3, 3.0);
    m_contrastSpin->setSingleStep(0.1);
    m_contrastSpin->setValue(1.0);
    lookForm->addRow(tr("Contrast:"), m_contrastSpin);
    m_rightCheck = new QCheckBox(tr("Against the right edge, as the game's are"));
    m_rightCheck->setChecked(true);
    lookForm->addRow(m_rightCheck);
    m_overCheck = new QCheckBox(tr("Name over the weapon, as CSO's are"));
    m_overCheck->setToolTip(tr("The weapon as large as the cell holds, the name written over it; else a weapon that would reach the "
                               "name is kept above it"));
    lookForm->addRow(m_overCheck);
    layout->addWidget(lookGroup);
    layout->addStretch(1);

    auto* outputGroup = new QGroupBox(tr("Output"));
    auto* outputForm = new QFormLayout(outputGroup);
    m_outputForm = outputForm;
    m_makeCombo = new QComboBox();
    m_makeCombo->setObjectName(QStringLiteral("make"));
    m_makeCombo->addItem(tr("Weapon list cells and kill icon"));
    m_makeCombo->addItem(tr("Only kill icons"));
    m_makeCombo->setToolTip(tr("Only kill icons: no weapon .txt files, only the sprite and hud.txt's d_ lines; a sheet of its own starts "
                               "one icon tall and grows as they are added"));
    outputForm->addRow(tr("Make:"), m_makeCombo);
    m_sheetEdit = new QLineEdit();
    m_sheetEdit->setObjectName(QStringLiteral("sheet"));
    m_sheetEdit->setPlaceholderText(tr("A sheet of its own"));
    m_sheetEdit->setToolTip(tr("An existing 640hud sheet to put the weapon in; the .txt files beside it tell which parts are taken. "
                               "Empty for a sheet of its own"));
    auto* sheetBrowse = new QPushButton(tr("Browse..."));
    outputForm->addRow(tr("Into sheet:"), UiUtils::browseRow(m_sheetEdit, sheetBrowse));
    m_cellsCombo = new QComboBox();
    m_cellsCombo->setObjectName(QStringLiteral("cells"));
    m_cellsCombo->setToolTip(tr("Where the weapon list cells go: room nothing uses, or the cells of a weapon of the sheet, which then "
                                "loses its icon"));
    outputForm->addRow(tr("Place:"), m_cellsCombo);
    m_largestCombo = new QComboBox();
    m_largestCombo->addItem(QStringLiteral("256 x 256"), 256);
    m_largestCombo->addItem(tr("512 x 512, not tried in the game"), 512);
    m_largestCombo->setToolTip(tr("When the sheet is full it is made larger, down then across, up to this; the parts already in it keep "
                                  "their places"));
    outputForm->addRow(tr("Largest sheet:"), m_largestCombo);
    m_deathCheck = new QCheckBox(tr("Kill icon"));
    m_deathCheck->setObjectName(QStringLiteral("death"));
    m_deathCheck->setToolTip(tr("The weapon's icon in the kill list, as the game's d_ icons, put in the same sheet"));
    m_deathEdit = new QLineEdit();
    m_deathEdit->setObjectName(QStringLiteral("deathName"));
    m_deathEdit->setPlaceholderText(QStringLiteral("ak47"));
    m_deathEdit->setToolTip(tr("The name the game sends when the weapon kills; hud.txt gets d_ and this name. For a plugin's weapon, "
                               "the name it gives the kill"));
    m_deathEdit->setEnabled(false);
    m_deathSizeCombo = new QComboBox();
    m_deathSizeCombo->addItem(QStringLiteral("48 x 16"), QSize(48, 16));
    m_deathSizeCombo->addItem(QStringLiteral("32 x 16"), QSize(32, 16));
    m_deathSizeCombo->setToolTip(tr("The game's are 48 x 16 for long weapons and 32 x 16 for pistols; on opening, the size of the game's "
                                    "icon of the name, else picked by the weapon's length. A picture fills a box 16 tall and as wide as its shape asks."));
    m_deathSizeCombo->setEnabled(false);
    auto* deathRow = new QHBoxLayout();
    deathRow->addWidget(m_deathCheck);
    deathRow->addWidget(m_deathEdit, 1);
    deathRow->addWidget(m_deathSizeCombo);
    outputForm->addRow(deathRow);
    m_hudEdit = new QLineEdit();
    m_hudEdit->setObjectName(QStringLiteral("hud"));
    m_hudEdit->setPlaceholderText(tr("Optional"));
    m_hudEdit->setToolTip(tr("The game's sprites/hud.txt: it is read, not changed; a copy with the kill icons' lines is written beside "
                             "the sprite. Without it only hud_additions.txt holds them"));
    auto* hudBrowse = new QPushButton(tr("Browse..."));
    outputForm->addRow(tr("Game's hud.txt:"), UiUtils::browseRow(m_hudEdit, hudBrowse));
    m_spriteEdit = new QLineEdit();
    m_spriteEdit->setPlaceholderText(QStringLiteral("640hud_weapon"));
    m_spriteEdit->setToolTip(tr("The sprite's name, in sprites/ of the game"));
    outputForm->addRow(tr("Sprite:"), m_spriteEdit);
    m_weaponEdit = new QLineEdit();
    m_weaponEdit->setPlaceholderText(QStringLiteral("weapon_name"));
    m_weaponEdit->setToolTip(tr("The weapon's hud .txt: its classname, or the name a plugin gives it"));
    outputForm->addRow(tr("Hud .txt:"), m_weaponEdit);
    m_outputEdit = new QLineEdit();
    m_outputEdit->setObjectName(QStringLiteral("output"));
    m_outputEdit->setPlaceholderText(QDir::toNativeSeparators(QDir(SettingsDialog::getOutputRootDir()).filePath(QStringLiteral("HudSprites"))));
    auto* outputBrowse = new QPushButton(tr("Browse..."));
    outputForm->addRow(tr("Folder:"), UiUtils::browseRow(m_outputEdit, outputBrowse));
    layout->addWidget(outputGroup);
    layout->addStretch(1);
    auto* buttons = new QHBoxLayout();
    auto* openButton = new QPushButton(tr("Open folder"));
    auto* folderButton = new QPushButton(tr("Add a folder of models..."));
    folderButton->setToolTip(tr("Every weapon of a folder onto the sheet, from its w_ model, else its p_ or v_; each gets its .txt and "
                                "kill icon named after it; with Only kill icons, its pictures too, d_ak47.png as d_ak47. Arrange "
                                "them, then Save sprite"));
    m_saveButton = new QPushButton(tr("Save sprite"));
    m_saveButton->setObjectName(QStringLiteral("save"));
    buttons->addWidget(folderButton);
    buttons->addStretch();
    buttons->addWidget(openButton);
    buttons->addWidget(m_saveButton);
    layout->addLayout(buttons);
    // no horizontal scrolling
    leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll->setMinimumWidth(left->minimumSizeHint().width() + leftScroll->verticalScrollBar()->sizeHint().width());

    // right: view and cells
    auto* right = new QWidget(splitter);
    auto* rightLayout = new QVBoxLayout(right);
    m_view = new StudioModelView(right);
    m_view->placeholder = tr("Open a model.");
    m_view->setOrthographic(true);
    m_view->setPlaying(false);
    m_view->setMinimumHeight(220);
    m_view->setTurnHandles(true);
    m_view->setToolTip(tr("Drag the red, green and blue rings to turn the model about X, Y and Z; drag elsewhere to look about it"));
    rightLayout->addWidget(m_view, 1);
    m_normalPreview = new QLabel();
    m_selectedPreview = new QLabel();
    for (QLabel* preview : { m_normalPreview, m_selectedPreview })
    {
        preview->setMinimumSize(hudicon::kCellWidth * 2, hudicon::kCellHeight * 2);
        preview->setAlignment(Qt::AlignCenter);
        preview->setStyleSheet(QStringLiteral("background: black;"));
    }
    // cells, sheet beside them
    auto* cellsRow = new QHBoxLayout();
    auto* cellsColumn = new QVBoxLayout();
    m_cellsPreview = new QWidget();
    auto* cellsPreviewLayout = new QVBoxLayout(m_cellsPreview);
    cellsPreviewLayout->setContentsMargins(0, 0, 0, 0);
    cellsPreviewLayout->addWidget(new QLabel(tr("In the list:")));
    cellsPreviewLayout->addWidget(m_normalPreview);
    cellsPreviewLayout->addWidget(new QLabel(tr("Selected:")));
    cellsPreviewLayout->addWidget(m_selectedPreview);
    cellsColumn->addWidget(m_cellsPreview);
    m_deathPreview = new QLabel();
    m_deathPreview->setMinimumHeight(16 * 3);
    m_deathPreview->setAlignment(Qt::AlignCenter);
    m_deathPreview->setStyleSheet(QStringLiteral("background: black;"));
    cellsColumn->addWidget(new QLabel(tr("Kill icon:")));
    cellsColumn->addWidget(m_deathPreview);
    m_deathNote = new QLabel();
    m_deathNote->setObjectName(QStringLiteral("deathNote"));
    m_deathNote->setWordWrap(true);
    m_deathNote->setMaximumWidth(hudicon::kCellWidth * 2);
    m_deathNote->setStyleSheet(QStringLiteral("color: gray;"));
    cellsColumn->addWidget(m_deathNote);
    cellsColumn->addStretch(1);
    cellsRow->addLayout(cellsColumn);
    // the sheet, its parts dragged about
    auto* boardColumn = new QVBoxLayout();
    m_board = new HudSheetBoard();
    m_board->setObjectName(QStringLiteral("board"));
    boardColumn->addWidget(m_board, 1);
    auto* boardButtons = new QHBoxLayout();
    auto* addButton = new QPushButton(tr("Add to sheet"));
    addButton->setObjectName(QStringLiteral("add"));
    addButton->setToolTip(tr("Keep the open weapon on the sheet; the next model opened is put on beside it"));
    auto* packButton = new QPushButton(tr("Pack"));
    packButton->setObjectName(QStringLiteral("pack"));
    packButton->setToolTip(tr("Put the parts that are not locked as tightly as they go, in the smallest sheet that holds them. Parts of "
                              "the sheet that move get their .txt lines rewritten in copies when saved"));
    auto* undoButton = new QPushButton(tr("Undo"));
    undoButton->setToolTip(tr("Ctrl+Z on the sheet"));
    m_boardInfo = new QLabel();
    auto* boardHelp = new QLabel(tr("Drag parts; drop one onto another to trade places; arrow keys move the one picked, Shift by 8; right-click for more; double-click a new weapon to edit it."));
    boardHelp->setWordWrap(true);
    boardHelp->setStyleSheet(QStringLiteral("color: gray;"));
    boardButtons->addWidget(addButton);
    boardButtons->addWidget(packButton);
    boardButtons->addWidget(undoButton);
    boardButtons->addWidget(m_boardInfo, 1);
    boardColumn->addLayout(boardButtons);
    auto* pointedLabel = new QLabel();
    pointedLabel->setObjectName(QStringLiteral("pointed"));
    pointedLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pointedLabel->setMinimumHeight(pointedLabel->fontMetrics().height());
    connect(m_board, &HudSheetBoard::pointed, pointedLabel, &QLabel::setText);
    boardColumn->addWidget(pointedLabel);
    boardColumn->addWidget(boardHelp);
    cellsRow->addLayout(boardColumn, 1);
    rightLayout->addLayout(cellsRow, 1);
    m_status = new QLabel();
    m_status->setObjectName(QStringLiteral("status"));
    m_status->setWordWrap(true);
    rightLayout->addWidget(m_status);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);

    m_renderTimer = new QTimer(this);
    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(120);
    connect(m_renderTimer, &QTimer::timeout, this, &HudSpriteDialog::render);

    connect(modelBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select the model"), QFileInfo(m_modelEdit->text()).absolutePath(),
                                                          tr("Studio models (*.mdl);;All files (*.*)"));
        if (path.isEmpty()) return;
        // a weapon kept stays; a new one begins
        if (m_liveKept) m_live = -1;
        m_liveRemoved = false;
        openModel(path);
    });
    connect(pictureBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select the kill icon picture"), QFileInfo(m_pictureEdit->text()).absolutePath(),
                                                          tr("Pictures (*.png *.bmp *.tga *.jpg *.jpeg);;All files (*.*)"));
        if (path.isEmpty()) return;
        if (m_liveKept) m_live = -1;
        m_liveRemoved = false;
        openPicture(path);
    });
    connect(m_pictureEdit, &QLineEdit::editingFinished, this, [this]() {
        const QString path = m_pictureEdit->text().trimmed();
        if (path.isEmpty() && !m_picture.isNull())
        {
            m_picture = QImage();
            if (m_model)
                render();
            else
                updateLive();
        }
        else if (QFileInfo::exists(path) && (m_live < 0 || QFileInfo(path) != QFileInfo(m_added[m_live].picture)))
        {
            if (m_liveKept) m_live = -1;
            m_liveRemoved = false;
            openPicture(path);
        }
    });
    connect(m_makeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &HudSpriteDialog::applyMode);
    connect(m_hudEdit, &QLineEdit::editingFinished, this, &HudSpriteDialog::scheduleRender);
    connect(m_modelEdit, &QLineEdit::editingFinished, this, [this]() {
        const QString path = m_modelEdit->text().trimmed();
        if (!QFileInfo::exists(path) || (m_model && m_live >= 0 && QFileInfo(path) == QFileInfo(m_added[m_live].model))) return;
        if (m_liveKept) m_live = -1;
        m_liveRemoved = false;
        openModel(path);
    });
    connect(outputBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Select the output folder"), outputFolder());
        if (!path.isEmpty()) m_outputEdit->setText(QDir::toNativeSeparators(path));
    });
    connect(openButton, &QPushButton::clicked, this, [this]() {
        QDir().mkpath(outputFolder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(outputFolder()));
    });
    connect(m_saveButton, &QPushButton::clicked, this, [this]() { save(); });
    connect(m_view, &StudioModelView::turnedByHandle, this, &HudSpriteDialog::turnByHandle);
    connect(sheetBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select a 640hud sheet"), QFileInfo(m_sheetEdit->text()).absolutePath(),
                                                          tr("Sprites (*.spr);;All files (*.*)"));
        if (!path.isEmpty()) openSheet(path);
    });
    connect(m_sheetEdit, &QLineEdit::editingFinished, this, [this]() {
        const QString path = m_sheetEdit->text().trimmed();
        if (path.isEmpty())
        {
            m_opened = QImage();
            m_openedName.clear();
            m_entries.clear();
            resetBoard();
        }
        else if (QFileInfo::exists(path))
            openSheet(path);
    });
    connect(m_cellsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &HudSpriteDialog::scheduleRender);
    connect(m_largestCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &HudSpriteDialog::scheduleRender);
    connect(m_deathSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &HudSpriteDialog::scheduleRender);
    connect(m_deathEdit, &QLineEdit::textChanged, this, &HudSpriteDialog::scheduleRender);
    connect(m_weaponEdit, &QLineEdit::textChanged, this, &HudSpriteDialog::scheduleRender);
    connect(m_deathCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_deathEdit->setEnabled(on);
        m_deathSizeCombo->setEnabled(on);
        scheduleRender();
    });
    connect(hudBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select the game's hud.txt"), QFileInfo(m_hudEdit->text()).absolutePath(),
                                                          tr("hud.txt (hud.txt);;Text files (*.txt)"));
        if (!path.isEmpty()) m_hudEdit->setText(QDir::toNativeSeparators(path));
        scheduleRender();
    });
    connect(addButton, &QPushButton::clicked, this, [this]() {
        pushUndo();
        if (m_liveRemoved)
        {
            m_liveRemoved = false;
            render();
        }
        commitLive();
        showSheetCells();
        if (m_live >= 0) m_status->setText(tr("%1 is on the sheet; open the next model.").arg(m_added[m_live].weapon));
    });
    connect(packButton, &QPushButton::clicked, this, &HudSpriteDialog::pack);
    connect(undoButton, &QPushButton::clicked, this, &HudSpriteDialog::undo);
    connect(m_board, &HudSheetBoard::changing, this, &HudSpriteDialog::pushUndo);
    connect(m_board, &HudSheetBoard::changed, this, &HudSpriteDialog::showBoardInfo);
    connect(m_board, &HudSheetBoard::undoRequested, this, &HudSpriteDialog::undo);
    connect(m_board, &HudSheetBoard::editRequested, this, &HudSpriteDialog::editWeapon);
    connect(m_board, &HudSheetBoard::removeRequested, this, &HudSpriteDialog::removePiece);
    connect(m_board, &HudSheetBoard::message, m_status, &QLabel::setText);
    resetBoard();
    connect(folderButton, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getExistingDirectory(this, tr("Select a folder of weapon models"), QFileInfo(m_modelEdit->text()).absolutePath());
        if (!path.isEmpty()) addFolder(path);
    });
    for (QDoubleSpinBox* spin : { m_turnSpin, m_tiltSpin, m_rollSpin, m_contrastSpin })
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &HudSpriteDialog::scheduleRender);
    connect(m_brightnessSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &HudSpriteDialog::scheduleRender);
    for (QCheckBox* check : { m_mirrorCheck, m_rightCheck, m_levelCheck, m_overCheck }) connect(check, &QCheckBox::toggled, this, &HudSpriteDialog::scheduleRender);
    connect(m_viewCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &HudSpriteDialog::scheduleRender);
    connect(m_handsCheck, &QCheckBox::toggled, this, [this]() {
        updateDrawn();
        m_view->clearModels();
        scheduleRender();
    });
    connect(m_labelCombo, &QComboBox::currentTextChanged, this, &HudSpriteDialog::scheduleRender);
}

HudSpriteDialog::~HudSpriteDialog() = default;

QString HudSpriteDialog::outputFolder() const
{
    const QString folder = m_outputEdit->text().trimmed();
    return folder.isEmpty() ? QDir(SettingsDialog::getOutputRootDir()).filePath(QStringLiteral("HudSprites")) : folder;
}

HudIconLook HudSpriteDialog::look() const
{
    HudIconLook look;
    look.label = m_labelCombo->currentText().trimmed().toUpper();
    look.brightness = m_brightnessSpin->value();
    look.contrast = static_cast<float>(m_contrastSpin->value());
    look.alignRight = m_rightCheck->isChecked();
    look.nameOverWeapon = m_overCheck->isChecked();
    return look;
}

void HudSpriteDialog::openModel(const QString& path)
{
    auto model = std::make_shared<StudioModel>();
    if (!model->Load(path.toStdString()))
    {
        m_status->setText(tr("Could not open %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    m_model = model;
    m_modelEdit->setText(QDir::toNativeSeparators(path));
    // hands found: the box can hide them, off at first
    m_hands = WeaponModelConverter::FindHandMeshes(*m_model);
    bool anyHands = false;
    for (const auto& part : m_hands)
        for (const auto& sub : part)
            for (const bool hand : sub) anyHands = anyHands || hand;
    {
        const QSignalBlocker blockHands(m_handsCheck);
        m_handsCheck->setChecked(false);
        m_handsCheck->setEnabled(anyHands);
    }
    updateDrawn();
    // a model's kill icon, not the last picture's
    if (!m_loading)
    {
        m_picture = QImage();
        m_pictureEdit->clear();
    }
    nameFrom(path);

    m_view->clearModels();
    m_view->addModel(m_drawn);
    m_view->fitView();
    m_shownLook = -1;
    // pick the view showing the most, then lay it level
    int bestView = 0;
    qint64 most = -1;
    bool upright = false;
    QSignalBlocker blockTurn(m_turnSpin);
    m_turnSpin->setValue(0.0);
    for (int view = 0; view < static_cast<int>(std::size(kLooks)); ++view)
    {
        const QImage weapon = drawWeapon(kLooks[view].yaw, kLooks[view].pitch);
        qint64 covered = 0;
        for (int y = 0; y < weapon.height(); ++y)
            for (int x = 0; x < weapon.width(); ++x) covered += qAlpha(weapon.pixel(x, y)) > 128 ? 1 : 0;
        if (covered > most)
        {
            most = covered;
            bestView = view;
            upright = weapon.height() > weapon.width();
        }
    }
    blockTurn.unblock();
    m_turnSpin->setValue(upright ? 90.0 : 0.0);
    const QSignalBlocker blockView(m_viewCombo);
    m_viewCombo->setCurrentIndex(bestView);
    // muzzle to the left
    const QImage seen = drawWeapon(kLooks[bestView].yaw, kLooks[bestView].pitch);
    if (!seen.isNull())
    {
        const QSignalBlocker blockMirror(m_mirrorCheck);
        const QImage level = m_levelCheck->isChecked() ? hudicon::Level(seen) : seen;
        m_mirrorCheck->setChecked(!hudicon::MuzzleLeft(level));
        pickKillSize(level.size());
    }
    render();
}

void HudSpriteDialog::openPicture(const QString& path)
{
    // Qt turns down 32-bit TGAs whose header gives no alpha bits
    const QImage picture = ImageUtils::loadImage(path);
    if (hudicon::PictureContent(picture).isNull())
    {
        m_status->setText(picture.isNull() ? tr("Could not open %1").arg(QDir::toNativeSeparators(path))
                                           : tr("Nothing is drawn in %1: black or clear is empty.").arg(QDir::toNativeSeparators(path)));
        return;
    }
    m_picture = picture;
    m_pictureEdit->setText(QDir::toNativeSeparators(path));
    // only kill icons, or the model's cells beside the picture's icon
    if (killOnly() || !m_model)
    {
        // named first, so the mode's change shows the icon with its name
        nameFrom(path);
        if (!killOnly())
        {
            const QSignalBlocker block(m_makeCombo);
            m_makeCombo->setCurrentIndex(1);
            if (!m_loading) pickKillSize(hudicon::PictureContent(picture).size(), true);
            applyMode();
            return;
        }
    }
    if (!m_loading) pickKillSize(hudicon::PictureContent(picture).size(), true);
    if (m_model && !killOnly())
        render();
    else
        updateLive();
}

void HudSpriteDialog::nameFrom(const QString& path)
{
    // w_m4a1 -> 640hud_m4a1, weapon_m4a1; d_m4a1.png -> m4a1
    QString stem = QFileInfo(path).completeBaseName();
    for (const char* prefix : { "w_", "p_", "v_", "d_" })
        if (stem.startsWith(QLatin1String(prefix), Qt::CaseInsensitive)) stem = stem.mid(2);
    if (m_spriteEdit->text().isEmpty()) m_spriteEdit->setText(killOnly() ? QStringLiteral("640hud_kills") : QStringLiteral("640hud_") + stem);
    // names given from the last file follow the new one
    if (m_weaponEdit->text().isEmpty() || m_weaponEdit->text() == QStringLiteral("weapon_") + m_lastStem)
        m_weaponEdit->setText(QStringLiteral("weapon_") + stem);
    if (m_deathEdit->text().isEmpty() || m_deathEdit->text() == m_lastStem) m_deathEdit->setText(stem);
    m_lastStem = stem;
}

void HudSpriteDialog::pickKillSize(QSize weapon, bool picture)
{
    QSize box = picture ? hudicon::PictureIconSize(weapon) : hudicon::DeathIconSize(weapon);
    // the game's own icon of the name keeps its size
    if (const hudicon::HudEntry* old = gameEntry(QStringLiteral("d_") + m_deathEdit->text().trimmed());
        old && old->rect.height() == 16 && old->rect.width() >= 16 && old->rect.width() <= hudicon::kSheetSize)
        box = old->rect.size();
    setKillSize(box);
}

void HudSpriteDialog::setKillSize(QSize box)
{
    const QSignalBlocker block(m_deathSizeCombo);
    if (!box.isValid()) box = m_deathSizeCombo->itemData(0).toSize();
    while (m_deathSizeCombo->count() > 2 && m_deathSizeCombo->itemData(2).toSize() != box) m_deathSizeCombo->removeItem(2);
    if (m_deathSizeCombo->findData(box) < 0) m_deathSizeCombo->addItem(QStringLiteral("%1 x %2").arg(box.width()).arg(box.height()), box);
    m_deathSizeCombo->setCurrentIndex(m_deathSizeCombo->findData(box));
}

const hudicon::HudEntry* HudSpriteDialog::gameEntry(const QString& name)
{
    const QString path = m_hudEdit->text().trimmed().isEmpty() ? QString() : QFileInfo(m_hudEdit->text().trimmed()).absoluteFilePath();
    if (path != m_gameHudPath)
    {
        m_gameHudPath = path;
        m_gameEntries = path.isEmpty() ? std::vector<hudicon::HudEntry>() : hudicon::ReadHudText(path);
    }
    for (const hudicon::HudEntry& entry : m_gameEntries)
        if (entry.name.compare(name, Qt::CaseInsensitive) == 0) return &entry;
    return nullptr;
}

bool HudSpriteDialog::killOnly() const
{
    return m_makeCombo->currentIndex() == 1;
}

QSize HudSpriteDialog::emptySheet() const
{
    // a kill icon sheet grows down from one icon tall
    return killOnly() ? QSize(hudicon::kSheetSize, 16) : QSize(hudicon::kSheetSize, hudicon::kSheetSize);
}

QImage HudSpriteDialog::killIcon(QSize box) const
{
    return m_picture.isNull() ? hudicon::MakeDeathIcon(m_weapon, look(), box) : hudicon::PictureDeathIcon(m_picture, look(), box);
}

void HudSpriteDialog::showMode()
{
    const bool only = killOnly();
    m_cellsPreview->setVisible(!only);
    for (QWidget* field : std::initializer_list<QWidget*>{ m_labelCombo, m_rightCheck, m_overCheck })
        m_lookForm->setRowVisible(field, !only);
    for (QWidget* field : std::initializer_list<QWidget*>{ m_cellsCombo, m_weaponEdit }) m_outputForm->setRowVisible(field, !only);
    {
        const QSignalBlocker block(m_deathCheck);
        if (only) m_deathCheck->setChecked(true);
        m_deathCheck->setEnabled(!only);
    }
    m_deathEdit->setEnabled(m_deathCheck->isChecked());
    m_deathSizeCombo->setEnabled(m_deathCheck->isChecked());
}

void HudSpriteDialog::applyMode()
{
    const bool only = killOnly();
    showMode();
    // the sprite's name given for the mode follows it
    const QString sprite = m_spriteEdit->text().trimmed();
    if (m_opened.isNull())
    {
        if (only && (sprite.isEmpty() || sprite == QStringLiteral("640hud_") + m_lastStem))
            m_spriteEdit->setText(QStringLiteral("640hud_kills"));
        else if (!only && sprite == QStringLiteral("640hud_kills"))
            m_spriteEdit->setText(m_lastStem.isEmpty() ? QString() : QStringLiteral("640hud_") + m_lastStem);
    }
    // a sheet of its own with nothing kept on it starts again at the mode's size
    const bool kept = std::any_of(m_added.begin(), m_added.end(), [&](const HudAddedWeapon& w) { return !w.removed; }) &&
                      !(m_added.size() == 1 && m_live == 0 && !m_liveKept);
    if (m_opened.isNull() && !kept)
    {
        resetBoard();
        if (!m_model) updateLive();
        return;
    }
    if (m_model && !only)
        render();
    else
        updateLive();
}

void HudSpriteDialog::updateDrawn()
{
    m_drawn = m_model;
    if (!m_model || !m_handsCheck->isChecked()) return;
    // a copy with the hands' triangles taken out
    auto drawn = std::make_shared<StudioModel>(*m_model);
    for (size_t part = 0; part < m_hands.size() && part < drawn->bodyParts.size(); ++part)
        for (size_t sub = 0; sub < m_hands[part].size() && sub < drawn->bodyParts[part].models.size(); ++sub)
            for (size_t mesh = 0; mesh < m_hands[part][sub].size() && mesh < drawn->bodyParts[part].models[sub].meshes.size(); ++mesh)
                if (m_hands[part][sub][mesh]) drawn->bodyParts[part].models[sub].meshes[mesh].triangles.clear();
    m_drawn = drawn;
}

void HudSpriteDialog::scheduleRender()
{
    // throttled while dragging
    if (!m_renderTimer->isActive()) m_renderTimer->start();
}

aiMatrix4x4 HudSpriteDialog::turning() const
{
    aiMatrix4x4 z, y, x;
    aiMatrix4x4::RotationZ(static_cast<float>(qDegreesToRadians(m_turnSpin->value())), z);
    aiMatrix4x4::RotationY(static_cast<float>(qDegreesToRadians(m_tiltSpin->value())), y);
    aiMatrix4x4::RotationX(static_cast<float>(qDegreesToRadians(m_rollSpin->value())), x);
    return z * y * x;
}

void HudSpriteDialog::turnByHandle(int axis, float degrees)
{
    if (!m_model) return;
    aiMatrix4x4 about;
    const float radians = qDegreesToRadians(degrees);
    if (axis == 0)
        aiMatrix4x4::RotationX(radians, about);
    else if (axis == 1)
        aiMatrix4x4::RotationY(radians, about);
    else
        aiMatrix4x4::RotationZ(radians, about);
    const aiMatrix4x4 m = about * turning();
    // decompose Z * Y * X back to turn, tilt and roll
    const double sine = std::clamp(-static_cast<double>(m.c1), -1.0, 1.0);
    const double tilt = std::asin(sine);
    const bool straight = std::abs(sine) > 0.9999;
    const double turn = straight ? std::atan2(-m.a2, m.b2) : std::atan2(m.b1, m.a1);
    const double roll = straight ? 0.0 : std::atan2(m.c2, m.c3);
    m_turnSpin->setValue(qRadiansToDegrees(turn));
    m_tiltSpin->setValue(qRadiansToDegrees(tilt));
    m_rollSpin->setValue(qRadiansToDegrees(roll));
    m_view->setPlacement(0, turning());
    m_view->recenter();
}

QImage HudSpriteDialog::drawWeapon(float yaw, float pitch)
{
    // first frame of the first sequence
    const float fps = m_model->sequences.empty() ? 30.0f : std::max(1.0f, m_model->sequences[0].fps);
    if (!m_render)
    {
        m_render = std::make_unique<StudioModelView>();
        m_render->setAttribute(Qt::WA_DontShowOnScreen);
        m_render->resize(kRenderWidth, kRenderHeight);
        m_render->setOrthographic(true);
        m_render->setPlaying(false);
        m_render->show();
    }
    m_render->clearModels();
    m_render->addModel(m_drawn);
    m_render->setSequence(0, 0);
    m_render->setPlacement(0, turning());
    m_render->setTime(0.5f / fps);
    m_render->setCameraAngles(yaw, pitch);
    m_render->fitView();
    // over black and white for coverage
    m_render->setBackground(Qt::black);
    const QImage overBlack = m_render->grabFramebuffer();
    m_render->setBackground(Qt::white);
    const QImage overWhite = m_render->grabFramebuffer();
    return hudicon::Separate(overBlack, overWhite);
}

void HudSpriteDialog::render()
{
    m_renderTimer->stop();
    // a picture's kill icon without a model
    if (!m_model)
    {
        updateLive();
        return;
    }
    const Look& seen = kLooks[std::max(0, m_viewCombo->currentIndex())];
    const float fps = m_model->sequences.empty() ? 30.0f : std::max(1.0f, m_model->sequences[0].fps);
    if (m_view->modelCount() == 0) m_view->addModel(m_drawn);
    m_view->setSequence(0, 0);
    m_view->setPlacement(0, turning());
    m_view->setTime(0.5f / fps);
    // reset the camera only when the view changes
    const int seenIndex = std::max(0, m_viewCombo->currentIndex());
    if (seenIndex != m_shownLook)
    {
        m_view->setCameraAngles(seen.yaw, seen.pitch);
        m_view->fitView();
        m_shownLook = seenIndex;
    }
    else
        m_view->recenter();
    m_weapon = drawWeapon(seen.yaw, seen.pitch);
    if (m_weapon.isNull())
    {
        m_status->setText(tr("Nothing of the model is in sight; turn it."));
        return;
    }
    if (m_levelCheck->isChecked()) m_weapon = hudicon::Level(m_weapon);
    if (m_mirrorCheck->isChecked()) m_weapon = m_weapon.mirrored(true, false);
    m_normalPreview->setPixmap(shown(hudicon::MakeCell(m_weapon, look(), false)));
    m_selectedPreview->setPixmap(shown(hudicon::MakeCell(m_weapon, look(), true)));
    m_status->clear();
    updateLive();
}

void HudSpriteDialog::openSheet(const QString& path)
{
    SpriteLoader sprite;
    bool loaded = false;
    try
    {
        loaded = sprite.loadFile(path.toStdString()) && !sprite.getFrames().empty() && !sprite.getFrames().front().image.isNull();
    }
    catch (const std::exception&)
    {
    }
    if (!loaded)
    {
        m_status->setText(tr("Could not open %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    m_opened = sprite.getFrames().front().image.convertToFormat(QImage::Format_RGB32);
    m_sheetEdit->setText(QDir::toNativeSeparators(path));
    // same name, so the .txt files naming it still do
    QString folder;
    hudicon::SheetPlace(path, folder, m_openedName);
    m_spriteEdit->setText(m_openedName);
    if (m_hudEdit->text().trimmed().isEmpty() && QFileInfo::exists(QDir(folder).filePath(QStringLiteral("hud.txt"))))
        m_hudEdit->setText(QDir::toNativeSeparators(QDir(folder).filePath(QStringLiteral("hud.txt"))));
    QStringList folders{ folder, QFileInfo(path).absolutePath() };
    if (!m_hudEdit->text().trimmed().isEmpty()) folders << QFileInfo(m_hudEdit->text().trimmed()).absolutePath();
    m_entries = hudicon::SheetEntries(folders, m_openedName);
    resetBoard();
}

void HudSpriteDialog::resetBoard()
{
    const QSize size = m_opened.isNull() ? emptySheet() : m_opened.size();
    m_board->setSheet(m_opened, size, m_opened.isNull() ? std::vector<hudicon::HudPiece>() : hudicon::SheetPieces(m_opened, m_entries));
    m_added.clear();
    m_live = -1;
    m_liveKept = false;
    m_liveRemoved = false;
    m_undo.clear();
    m_board->setLive(-1);
    showSheetCells();
    showBoardInfo();
    scheduleRender();
}

void HudSpriteDialog::showSheetCells()
{
    const int liveOver = m_live >= 0 ? m_added[m_live].overId : 0;
    const QSignalBlocker block(m_cellsCombo);
    m_cellsCombo->clear();
    // free room, or a weapon's cells of the sheet taken over
    m_cellsCombo->addItem(tr("In free room"), -1);
    for (const hudicon::HudPiece& piece : m_board->pieces())
    {
        if (piece.added >= 0 || (piece.removed && piece.id != liveOver)) continue;
        for (const hudicon::HudEntry& entry : piece.entries)
            if (entry.name.compare(QStringLiteral("weapon"), Qt::CaseInsensitive) == 0)
            {
                m_cellsCombo->addItem(tr("Over the cells of %1").arg(entry.file), piece.id);
                break;
            }
    }
    m_cellsCombo->setCurrentIndex(std::max(0, m_cellsCombo->findData(liveOver > 0 ? liveOver : -1)));
}

void HudSpriteDialog::showBoardInfo()
{
    const QSize size = m_board->sheetSize();
    qint64 used = 0;
    int parts = 0, added = 0, kills = 0;
    for (const hudicon::HudPiece& piece : m_board->pieces())
    {
        if (piece.removed) continue;
        used += qint64(piece.rect.width()) * piece.rect.height();
        parts++;
        added += piece.added >= 0 && !piece.kill ? 1 : 0;
        kills += piece.added >= 0 && piece.kill ? 1 : 0;
    }
    m_boardInfo->setText(tr("%1 x %2, %3 parts, %4 new weapons, %5 new kill icons, %6% used")
                             .arg(size.width())
                             .arg(size.height())
                             .arg(parts)
                             .arg(added)
                             .arg(kills)
                             .arg(size.isEmpty() ? 0 : int(100 * used / (qint64(size.width()) * size.height()))));
}

namespace
{
// room for a box, the sheet made larger up to largest when there is none; (-1, -1) then
QPoint placeOnBoard(const std::vector<hudicon::HudPiece>& pieces, QSize& size, QSize box, bool leftFirst, int largest)
{
    std::vector<QRect> taken;
    for (const hudicon::HudPiece& piece : pieces)
        if (!piece.removed) taken.push_back(piece.rect);
    for (;;)
    {
        const QPoint at = hudicon::FindRoom(size, taken, box, leftFirst);
        if (at.x() >= 0) return at;
        const QSize grown = hudicon::GrownSheet(size, largest);
        if (grown.isEmpty()) return QPoint(-1, -1);
        size = grown;
    }
}

bool clearOf(const std::vector<hudicon::HudPiece>& pieces, QSize size, const QRect& rect)
{
    if (!QRect(QPoint(0, 0), size).contains(rect)) return false;
    for (const hudicon::HudPiece& piece : pieces)
        if (!piece.removed && piece.rect.intersects(rect)) return false;
    return true;
}

int nextId(const std::vector<hudicon::HudPiece>& pieces)
{
    int id = 0;
    for (const hudicon::HudPiece& piece : pieces) id = std::max(id, piece.id);
    return id + 1;
}

// on the sheet: its cells, or the kill icon of one making only that
bool onSheet(const std::vector<hudicon::HudPiece>& pieces, int added, bool cells)
{
    return std::any_of(pieces.begin(), pieces.end(), [&](const hudicon::HudPiece& p) { return !p.removed && p.added == added && p.kill != cells; });
}

// a part of the sheet opened that is only the game's kill icon of this name
bool isGameKill(const hudicon::HudPiece& piece, const QString& kill)
{
    const QString name = QStringLiteral("d_") + kill;
    return piece.added < 0 && !kill.isEmpty() && !piece.entries.empty() &&
           std::all_of(piece.entries.begin(), piece.entries.end(), [&](const hudicon::HudEntry& e) { return e.name.compare(name, Qt::CaseInsensitive) == 0; });
}
}

HudSpriteDialog::HudAddedWeapon HudSpriteDialog::currentWeapon() const
{
    HudAddedWeapon weapon;
    weapon.cells = !killOnly();
    weapon.picture = m_picture.isNull() ? QString() : m_pictureEdit->text().trimmed();
    // a picture's kill icon needs no model
    weapon.model = weapon.cells || weapon.picture.isEmpty() ? m_modelEdit->text().trimmed() : QString();
    weapon.weapon = !weapon.cells ? QString()
                    : m_weaponEdit->text().trimmed().isEmpty() ? m_weaponEdit->placeholderText()
                                                               : m_weaponEdit->text().trimmed();
    weapon.kill = m_deathCheck->isChecked() ? m_deathEdit->text().trimmed() : QString();
    weapon.view = m_viewCombo->currentIndex();
    weapon.turn = m_turnSpin->value();
    weapon.tilt = m_tiltSpin->value();
    weapon.roll = m_rollSpin->value();
    weapon.contrast = m_contrastSpin->value();
    weapon.mirror = m_mirrorCheck->isChecked();
    weapon.level = m_levelCheck->isChecked();
    weapon.right = m_rightCheck->isChecked();
    weapon.over = m_overCheck->isChecked();
    weapon.hands = m_handsCheck->isChecked();
    weapon.label = m_labelCombo->currentText();
    weapon.brightness = m_brightnessSpin->value();
    weapon.killSize = m_deathSizeCombo->currentData().toSize();
    return weapon;
}

void HudSpriteDialog::updateLive()
{
    const bool cells = !killOnly();
    // the cells come from the model; a kill icon from it or a picture
    if ((cells || m_picture.isNull()) && m_weapon.isNull()) return;
    if (m_liveRemoved || m_loading) return;
    std::vector<hudicon::HudPiece> pieces = m_board->pieces();
    QSize size = m_board->sheetSize();
    const int largest = m_largestCombo->currentData().toInt();
    if (m_live < 0)
    {
        m_added.push_back({});
        m_live = static_cast<int>(m_added.size()) - 1;
        m_liveKept = false;
    }
    const int overBefore = m_added[m_live].overId, killOverBefore = m_added[m_live].killOverId;
    HudAddedWeapon& weapon = m_added[m_live];
    weapon = currentWeapon();
    weapon.overId = overBefore;
    weapon.killOverId = killOverBefore;
    auto indexOf = [&](bool kill) {
        for (size_t i = 0; i < pieces.size(); ++i)
            if (!pieces[i].removed && pieces[i].added == m_live && pieces[i].kill == kill) return static_cast<int>(i);
        return -1;
    };
    auto byId = [&](int id) {
        for (size_t i = 0; i < pieces.size(); ++i)
            if (pieces[i].id == id && id > 0) return static_cast<int>(i);
        return -1;
    };

    // a weapon of the sheet whose cells it takes, or free room
    const int over = cells ? m_cellsCombo->currentData().toInt() : -1;
    if (over != (weapon.overId > 0 ? weapon.overId : -1))
    {
        if (const int old = byId(weapon.overId); old >= 0) pieces[old].removed = false;
        weapon.overId = 0;
        if (const int taken = byId(over); taken >= 0 && !pieces[taken].removed)
        {
            pieces[taken].removed = true;
            weapon.overId = over;
        }
        if (const int own = indexOf(false); own >= 0) pieces.erase(pieces.begin() + own);
    }
    // only kill icons: no cells
    if (!cells)
        if (const int own = indexOf(false); own >= 0) pieces.erase(pieces.begin() + own);

    // the sheet's own kill icon of the name gives its place
    int killOver = 0;
    for (const hudicon::HudPiece& piece : pieces)
        if (isGameKill(piece, weapon.kill) && (!piece.removed || piece.id == killOverBefore))
        {
            killOver = piece.id;
            break;
        }
    if (killOver != killOverBefore)
    {
        if (const int old = byId(killOverBefore); old >= 0) pieces[old].removed = false;
        if (const int taken = byId(killOver); taken >= 0) pieces[taken].removed = true;
        weapon.killOverId = killOver;
        if (const int kill = indexOf(true); kill >= 0) pieces.erase(pieces.begin() + kill);
    }

    QString error;
    int own = indexOf(false);
    if (cells && own < 0)
    {
        QPoint at(-1, -1);
        const QSize cellsSize(hudicon::kCellWidth, 2 * hudicon::kCellHeight);
        if (const int taken = byId(weapon.overId); taken >= 0 && clearOf(pieces, size, QRect(pieces[taken].rect.topLeft(), cellsSize)))
            at = pieces[taken].rect.topLeft();
        if (at.x() < 0) at = placeOnBoard(pieces, size, cellsSize, true, largest);
        if (at.x() < 0)
            error = tr("The sheet has no room left for the weapon list cells, even at %1 x %1. Choose a larger sheet, Pack it, clear a part, "
                       "or leave Into sheet empty for a sheet of its own.")
                        .arg(largest);
        else
        {
            hudicon::HudPiece piece;
            piece.id = nextId(pieces);
            piece.rect = QRect(at, cellsSize);
            piece.added = m_live;
            pieces.push_back(piece);
            own = static_cast<int>(pieces.size()) - 1;
        }
    }
    if (own >= 0)
    {
        QImage image(hudicon::kCellWidth, 2 * hudicon::kCellHeight, QImage::Format_RGB32);
        image.fill(Qt::black);
        {
            QPainter painter(&image);
            painter.drawImage(0, 0, hudicon::MakeCell(m_weapon, look(), false));
            painter.drawImage(0, hudicon::kCellHeight, hudicon::MakeCell(m_weapon, look(), true));
        }
        pieces[own].image = image;
        pieces[own].label = tr("New: %1, its list cells").arg(weapon.weapon);
    }

    int kill = indexOf(true);
    const QSize box = m_deathSizeCombo->currentData().toSize();
    if (m_deathCheck->isChecked() && weapon.kill.isEmpty() && error.isEmpty())
        error = tr("Give the kill icon's name: the one the game sends when the weapon kills.");
    if ((own >= 0 || !cells) && !weapon.kill.isEmpty())
    {
        // a new size stays where it was when it can
        if (kill >= 0 && pieces[kill].rect.size() != box)
        {
            const QRect same(pieces[kill].rect.topLeft(), box);
            const int id = pieces[kill].id;
            pieces.erase(pieces.begin() + kill);
            kill = -1;
            if (clearOf(pieces, size, same))
            {
                hudicon::HudPiece piece;
                piece.id = id;
                piece.rect = same;
                piece.added = m_live;
                piece.kill = true;
                pieces.push_back(piece);
                kill = static_cast<int>(pieces.size()) - 1;
            }
        }
        if (kill < 0)
        {
            QPoint at(-1, -1);
            if (const int taken = byId(weapon.killOverId); taken >= 0 && clearOf(pieces, size, QRect(pieces[taken].rect.topLeft(), box)))
                at = pieces[taken].rect.topLeft();
            if (at.x() < 0) at = placeOnBoard(pieces, size, box, false, largest);
            if (at.x() < 0)
                error = tr("The sheet has no room left for the kill icon, even at %1 x %1. Choose a larger sheet, Pack it, or clear a part.").arg(largest);
            else
            {
                hudicon::HudPiece piece;
                piece.id = nextId(pieces);
                piece.rect = QRect(at, box);
                piece.added = m_live;
                piece.kill = true;
                pieces.push_back(piece);
                kill = static_cast<int>(pieces.size()) - 1;
            }
        }
        if (kill >= 0)
        {
            pieces[kill].image = killIcon(box);
            pieces[kill].label = tr("New: the kill icon d_%1").arg(weapon.kill);
        }
    }
    else if (kill >= 0)
        pieces.erase(pieces.begin() + kill);
    // where the icon goes in the game
    QString note;
    if (!weapon.kill.isEmpty())
    {
        if (const int taken = byId(weapon.killOverId); taken >= 0)
            note = tr("Takes the place of d_%1 in this sheet.").arg(weapon.kill);
        else if (const hudicon::HudEntry* old = gameEntry(QStringLiteral("d_") + weapon.kill))
            note = tr("Replaces the game's d_%1, now in %2 at %3, %4, %5 x %6: its hud.txt line will name this sheet.")
                       .arg(weapon.kill, old->sprite)
                       .arg(old->rect.x())
                       .arg(old->rect.y())
                       .arg(old->rect.width())
                       .arg(old->rect.height());
        else if (!m_gameHudPath.isEmpty())
            note = tr("d_%1 is new to hud.txt.").arg(weapon.kill);
        else
            note = tr("Give the game's hud.txt to see whether d_%1 is the game's.").arg(weapon.kill);
    }
    m_deathNote->setText(note);
    m_board->setPieces(std::move(pieces), size);
    m_board->setLive(m_live);
    if (!error.isEmpty()) m_status->setText(error);
    if (m_deathCheck->isChecked())
        m_deathPreview->setPixmap(QPixmap::fromImage(killIcon(box).scaled(box * 3, Qt::KeepAspectRatio, Qt::FastTransformation)));
    else
        m_deathPreview->clear();
    showBoardInfo();
}

void HudSpriteDialog::commitLive()
{
    if (m_live < 0) return;
    std::vector<hudicon::HudPiece> pieces = m_board->pieces();
    HudAddedWeapon& weapon = m_added[m_live];
    // the names as they are typed now
    if (!m_liveRemoved)
    {
        const HudAddedWeapon now = currentWeapon();
        if (weapon.cells) weapon.weapon = now.weapon;
        if (!weapon.kill.isEmpty() && !now.kill.isEmpty()) weapon.kill = now.kill;
        for (hudicon::HudPiece& piece : pieces)
            if (piece.added == m_live)
                piece.label = piece.kill ? tr("New: the kill icon d_%1").arg(weapon.kill) : tr("New: %1, its list cells").arg(weapon.weapon);
    }
    if (!onSheet(pieces, m_live, weapon.cells) || weapon.removed)
    {
        weapon.removed = true;
        const int live = m_live;
        std::erase_if(pieces, [&](const hudicon::HudPiece& p) { return p.added == live; });
        // the places it took back
        for (hudicon::HudPiece& piece : pieces)
            if (piece.id > 0 && (piece.id == weapon.overId || piece.id == weapon.killOverId)) piece.removed = false;
        m_board->setPieces(std::move(pieces), m_board->sheetSize());
        m_live = -1;
        m_board->setLive(-1);
        return;
    }
    // what had the same names gives way
    for (size_t i = 0; i < m_added.size(); ++i)
    {
        const int other = static_cast<int>(i);
        if (other == m_live || m_added[i].removed) continue;
        const bool sameKill = !weapon.kill.isEmpty() && m_added[i].kill.compare(weapon.kill, Qt::CaseInsensitive) == 0;
        if (!weapon.weapon.isEmpty() && m_added[i].weapon.compare(weapon.weapon, Qt::CaseInsensitive) == 0)
        {
            m_added[i].removed = true;
            std::erase_if(pieces, [&](const hudicon::HudPiece& p) { return p.added == other; });
        }
        else if (sameKill && !m_added[i].cells)
        {
            // one making only that icon is gone with it
            m_added[i].removed = true;
            std::erase_if(pieces, [&](const hudicon::HudPiece& p) { return p.added == other; });
        }
        else if (sameKill)
        {
            m_added[i].kill.clear();
            std::erase_if(pieces, [&](const hudicon::HudPiece& p) { return p.added == other && p.kill; });
        }
        // the sheet's icon of the name stays cleared: this one is it now
        if (sameKill) m_added[i].killOverId = 0;
    }
    for (hudicon::HudPiece& piece : pieces)
    {
        if (piece.added >= 0 || piece.removed || piece.entries.empty()) continue;
        const bool sameWeapon = !weapon.weapon.isEmpty() && std::all_of(piece.entries.begin(), piece.entries.end(), [&](const hudicon::HudEntry& e) {
            return e.file.compare(weapon.weapon, Qt::CaseInsensitive) == 0;
        });
        if (sameWeapon || isGameKill(piece, weapon.kill)) piece.removed = true;
    }
    m_board->setPieces(std::move(pieces), m_board->sheetSize());
    m_liveKept = true;
    showBoardInfo();
}

void HudSpriteDialog::editWeapon(int added)
{
    if (added < 0 || added >= static_cast<int>(m_added.size()) || added == m_live || m_added[added].removed) return;
    if (m_live >= 0 && !m_liveRemoved) commitLive();
    const HudAddedWeapon weapon = m_added[added];
    m_live = added;
    m_liveKept = true;
    m_liveRemoved = false;
    m_loading = true;
    if (!weapon.model.isEmpty()) openModel(weapon.model);
    m_loading = false;
    {
        // set back as it was made
        std::vector<std::unique_ptr<QSignalBlocker>> blocks;
        for (QObject* box : std::initializer_list<QObject*>{ m_viewCombo, m_turnSpin, m_tiltSpin, m_rollSpin, m_contrastSpin, m_mirrorCheck, m_levelCheck,
                                                             m_rightCheck, m_overCheck, m_handsCheck, m_labelCombo, m_brightnessSpin, m_deathSizeCombo,
                                                             m_deathCheck, m_deathEdit, m_weaponEdit, m_makeCombo })
            blocks.push_back(std::make_unique<QSignalBlocker>(box));
        m_makeCombo->setCurrentIndex(weapon.cells ? 0 : 1);
        m_picture = weapon.picture.isEmpty() ? QImage() : ImageUtils::loadImage(weapon.picture);
        m_pictureEdit->setText(QDir::toNativeSeparators(weapon.picture));
        m_viewCombo->setCurrentIndex(weapon.view);
        m_turnSpin->setValue(weapon.turn);
        m_tiltSpin->setValue(weapon.tilt);
        m_rollSpin->setValue(weapon.roll);
        m_contrastSpin->setValue(weapon.contrast);
        m_mirrorCheck->setChecked(weapon.mirror);
        m_levelCheck->setChecked(weapon.level);
        m_rightCheck->setChecked(weapon.right);
        m_overCheck->setChecked(weapon.over);
        m_handsCheck->setChecked(weapon.hands && m_handsCheck->isEnabled());
        m_labelCombo->setCurrentText(weapon.label);
        m_brightnessSpin->setValue(weapon.brightness);
        setKillSize(weapon.killSize);
        m_deathCheck->setChecked(!weapon.kill.isEmpty());
        m_deathEdit->setEnabled(!weapon.kill.isEmpty());
        m_deathSizeCombo->setEnabled(!weapon.kill.isEmpty());
        if (!weapon.kill.isEmpty()) m_deathEdit->setText(weapon.kill);
        if (weapon.cells) m_weaponEdit->setText(weapon.weapon);
    }
    showMode();
    updateDrawn();
    m_view->clearModels();
    showSheetCells();
    m_shownLook = -1;
    if (m_model && !weapon.model.isEmpty())
        render();
    else
        updateLive();
    m_status->setText(tr("Editing %1: its parts on the sheet change with the settings.").arg(weapon.cells ? weapon.weapon : QStringLiteral("d_") + weapon.kill));
}

void HudSpriteDialog::removePiece(int id)
{
    std::vector<hudicon::HudPiece> pieces = m_board->pieces();
    const auto found = std::find_if(pieces.begin(), pieces.end(), [&](const hudicon::HudPiece& p) { return p.id == id && !p.removed; });
    if (found == pieces.end()) return;
    pushUndo();
    if (const int added = found->added; added >= 0)
    {
        const int over = m_added[added].overId, killOver = m_added[added].killOverId;
        m_added[added].removed = true;
        std::erase_if(pieces, [&](const hudicon::HudPiece& p) { return p.added == added; });
        for (hudicon::HudPiece& piece : pieces)
            if (piece.id > 0 && (piece.id == over || piece.id == killOver)) piece.removed = false;
        if (added == m_live)
        {
            m_live = -1;
            m_liveRemoved = true;
        }
    }
    else
        found->removed = true;
    m_board->setPieces(std::move(pieces), m_board->sheetSize());
    m_board->setLive(m_live);
    showSheetCells();
    showBoardInfo();
}

void HudSpriteDialog::pack()
{
    std::vector<hudicon::HudPiece> pieces = m_board->pieces();
    QSize size = m_board->sheetSize();
    const QSize minimum = m_opened.isNull() ? emptySheet()
                                            : QSize(std::min(m_opened.width(), hudicon::kSheetSize), std::min(m_opened.height(), hudicon::kSheetSize));
    if (!hudicon::PackPieces(pieces, size, minimum, m_largestCombo->currentData().toInt()))
    {
        m_status->setText(tr("The parts do not fit even at %1 x %1; nothing was moved.").arg(m_largestCombo->currentData().toInt()));
        return;
    }
    pushUndo();
    int moved = 0;
    for (const hudicon::HudPiece& piece : pieces)
        moved += piece.added < 0 && !piece.removed && !piece.entries.empty() && piece.rect.topLeft() != piece.from.topLeft() ? 1 : 0;
    m_board->setPieces(std::move(pieces), size);
    showBoardInfo();
    m_status->setText(moved > 0 ? tr("Packed into %1 x %2. %3 parts of the sheet moved: saving writes copies of their .txt files with the new places.")
                                      .arg(size.width())
                                      .arg(size.height())
                                      .arg(moved)
                                : tr("Packed into %1 x %2.").arg(size.width()).arg(size.height()));
}

void HudSpriteDialog::pushUndo()
{
    m_undo.push_back({ m_board->pieces(), m_board->sheetSize(), m_added, m_live, m_liveKept, m_liveRemoved });
    if (m_undo.size() > 50) m_undo.erase(m_undo.begin());
}

void HudSpriteDialog::undo()
{
    if (m_undo.empty()) return;
    HudBoardState state = std::move(m_undo.back());
    m_undo.pop_back();
    m_added = std::move(state.added);
    m_live = state.live;
    m_liveKept = state.liveKept;
    m_liveRemoved = state.liveRemoved;
    m_board->setPieces(std::move(state.pieces), state.size);
    m_board->setLive(m_live);
    showSheetCells();
    showBoardInfo();
}

QString HudSpriteDialog::spriteName() const
{
    return QDir::fromNativeSeparators(m_spriteEdit->text().trimmed().isEmpty() ? m_spriteEdit->placeholderText() : m_spriteEdit->text().trimmed());
}

bool HudSpriteDialog::save()
{
    if (m_live >= 0 && !m_liveRemoved) commitLive();
    const std::vector<hudicon::HudPiece>& pieces = m_board->pieces();
    auto partOf = [&](int added, bool kill) -> const hudicon::HudPiece* {
        for (const hudicon::HudPiece& piece : pieces)
            if (!piece.removed && piece.added == added && piece.kill == kill) return &piece;
        return nullptr;
    };
    std::vector<int> kept;
    for (size_t i = 0; i < m_added.size(); ++i)
        if (!m_added[i].removed && partOf(static_cast<int>(i), !m_added[i].cells)) kept.push_back(static_cast<int>(i));
    std::vector<hudicon::HudMove> moves;
    bool cleared = false;
    for (const hudicon::HudPiece& piece : pieces)
    {
        if (piece.added >= 0 || piece.from.isEmpty()) continue;
        cleared = cleared || piece.removed;
        if (!piece.removed && piece.rect.topLeft() != piece.from.topLeft()) moves.push_back({ piece.from, piece.rect.topLeft() - piece.from.topLeft() });
    }
    if (kept.empty() && moves.empty() && !cleared)
    {
        m_status->setText(tr("Open a model first."));
        return false;
    }
    const QString sprite = spriteName();
    const QDir folder(outputFolder());
    const QString spritePath = folder.filePath(sprite + QStringLiteral(".spr"));
    QDir().mkpath(QFileInfo(spritePath).absolutePath());

    // what was read is not written over without a copy of it
    QStringList read{ QFileInfo(m_sheetEdit->text().trimmed()).absoluteFilePath(), QFileInfo(m_hudEdit->text().trimmed()).absoluteFilePath() };
    for (const hudicon::HudPiece& piece : pieces)
        for (const hudicon::HudEntry& entry : piece.entries) read << entry.path;
    auto keepOld = [&](const QString& target) {
        const QString path = QFileInfo(target).absoluteFilePath();
        if (read.contains(path, Qt::CaseInsensitive) && QFileInfo::exists(path) && !QFileInfo::exists(path + QStringLiteral(".bak")))
            QFile::copy(path, path + QStringLiteral(".bak"));
    };
    auto writeText = [&](const QString& name, const QByteArray& bytes) {
        keepOld(folder.filePath(name));
        QFile file(folder.filePath(name));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        return file.write(bytes) == bytes.size();
    };
    const QImage sheet = m_board->sheet();
    keepOld(spritePath);
    if (!hudicon::WriteSprite(sheet, spritePath.toStdString()))
    {
        m_status->setText(tr("Could not write %1").arg(QDir::toNativeSeparators(spritePath)));
        return false;
    }
    sheet.save(folder.filePath(sprite + QStringLiteral(".png")));

    QStringList written, failed;
    QString killLines;
    for (const int i : kept)
    {
        if (const hudicon::HudPiece* cells = partOf(i, false); cells && m_added[i].cells)
        {
            const QString name = m_added[i].weapon + QStringLiteral(".txt");
            (writeText(name, hudicon::HudText(sprite, cells->rect.topLeft()).toUtf8()) ? written : failed) << name;
        }
        if (const hudicon::HudPiece* kill = partOf(i, true); kill && !m_added[i].kill.isEmpty())
            killLines += hudicon::DeathLines(m_added[i].kill, sprite, kill->rect);
    }
    // the .txt files naming the sheet: moved lines moved, and hud.txt with the kill icons
    const QString hudPath = m_hudEdit->text().trimmed().isEmpty() ? QString() : QFileInfo(m_hudEdit->text().trimmed()).absoluteFilePath();
    QStringList sources;
    for (const hudicon::HudPiece& piece : pieces)
        for (const hudicon::HudEntry& entry : piece.entries)
            if (!sources.contains(entry.path, Qt::CaseInsensitive)) sources << entry.path;
    if (!hudPath.isEmpty() && !sources.contains(hudPath, Qt::CaseInsensitive)) sources << hudPath;
    QStringList rewritten;
    bool hudWritten = false;
    for (const QString& source : sources)
    {
        const QString name = QFileInfo(source).fileName();
        if (written.contains(name, Qt::CaseInsensitive) || name.compare(QStringLiteral("hud_additions.txt"), Qt::CaseInsensitive) == 0) continue;
        QFile file(source);
        if (!file.open(QIODevice::ReadOnly))
        {
            failed << name;
            continue;
        }
        QString text = QString::fromLatin1(file.readAll());
        file.close();
        bool changed = false;
        if (!m_openedName.isEmpty()) text = hudicon::MoveHudLines(text, m_openedName, sprite, moves, changed);
        const bool isHud = source.compare(hudPath, Qt::CaseInsensitive) == 0;
        if (isHud && !killLines.isEmpty())
        {
            text = hudicon::WithHudLines(text, killLines);
            changed = true;
        }
        if (!changed) continue;
        if (!writeText(name, text.toLatin1()))
            failed << name;
        else if (isHud)
            hudWritten = true;
        else
            rewritten << name;
    }
    if (!killLines.isEmpty() && !writeText(QStringLiteral("hud_additions.txt"), killLines.toUtf8())) failed << QStringLiteral("hud_additions.txt");

    QString text = tr("Written: %1").arg(QDir::toNativeSeparators(spritePath));
    if (!written.isEmpty()) text += QStringLiteral(", ") + written.join(QStringLiteral(", "));
    if (!killLines.isEmpty()) text += tr(", the kill icons' lines in hud_additions.txt");
    if (hudWritten) text += tr(" and in a copy of hud.txt");
    if (!rewritten.isEmpty()) text += tr(", and %1 with the moved parts' places").arg(rewritten.join(QStringLiteral(", ")));
    if (sheet.size() != (m_opened.isNull() ? emptySheet() : m_opened.size()))
        text += tr(". The sheet is %1 x %2").arg(sheet.width()).arg(sheet.height());
    if (!failed.isEmpty()) text += tr(". Not written: %1").arg(failed.join(QStringLiteral(", ")));
    m_status->setText(text + tr(". Copy them into sprites/ of the game."));
    showSheetCells();
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("^2HUD sprite written: %1^7").arg(QDir::toNativeSeparators(spritePath)));
    return failed.isEmpty();
}

int HudSpriteDialog::addFolder(const QString& path)
{
    // one model a weapon: its w_, else its p_, else its v_
    std::map<QString, QString> chosen;
    std::map<QString, int> rank;
    for (const QFileInfo& file : QDir(path).entryInfoList({ QStringLiteral("*.mdl") }, QDir::Files, QDir::Name))
    {
        QString stem = file.completeBaseName();
        int order = 3;
        for (const char* prefix : { "w_", "p_", "v_" })
            if (stem.startsWith(QLatin1String(prefix), Qt::CaseInsensitive))
            {
                order = prefix[0] == 'w' ? 0 : prefix[0] == 'p' ? 1 : 2;
                stem = stem.mid(2);
            }
        // a model's texture file (nameT.mdl) and sequence files (name01.mdl) are not weapons
        const QString base = file.completeBaseName();
        QFile head(file.absoluteFilePath());
        if (!head.open(QIODevice::ReadOnly) || head.read(4) != QByteArrayLiteral("IDST")) continue;
        if (base.endsWith(QLatin1Char('T'), Qt::CaseInsensitive) && QFileInfo::exists(QDir(path).filePath(base.chopped(1) + QStringLiteral(".mdl")))) continue;
        const QString key = stem.toLower();
        if (!rank.count(key) || order < rank[key])
        {
            rank[key] = order;
            chosen[key] = file.absoluteFilePath();
        }
    }
    // only kill icons: drawn ones too, before a model of the same name
    if (killOnly())
        for (const QFileInfo& file : QDir(path).entryInfoList({ QStringLiteral("*.png"), QStringLiteral("*.bmp"), QStringLiteral("*.tga"),
                                                                QStringLiteral("*.jpg"), QStringLiteral("*.jpeg") },
                                                              QDir::Files, QDir::Name))
        {
            QString stem = file.completeBaseName();
            if (stem.startsWith(QStringLiteral("d_"), Qt::CaseInsensitive)) stem = stem.mid(2);
            const QString key = stem.toLower();
            if (!rank.count(key) || rank[key] >= 0)
            {
                rank[key] = -1;
                chosen[key] = file.absoluteFilePath();
            }
        }
    pushUndo();
    if (m_live >= 0 && !m_liveRemoved) commitLive();
    int added = 0;
    QStringList failed;
    for (const auto& [key, file] : chosen)
    {
        const bool picture = rank[key] < 0;
        QString stem = QFileInfo(file).completeBaseName();
        if ((rank[key] >= 0 && rank[key] < 3) || (picture && stem.startsWith(QStringLiteral("d_"), Qt::CaseInsensitive))) stem = stem.mid(2);
        m_live = -1;
        m_liveRemoved = false;
        {
            const QSignalBlocker blockCells(m_cellsCombo);
            m_cellsCombo->setCurrentIndex(0);
        }
        m_weaponEdit->setText(QStringLiteral("weapon_") + stem);
        m_deathEdit->setText(stem);
        if (picture)
            openPicture(file);
        else
            openModel(file);
        const bool on = m_live >= 0 && onSheet(m_board->pieces(), m_live, !killOnly());
        commitLive();
        if (on)
            added++;
        else
            failed << QFileInfo(file).fileName();
        QCoreApplication::processEvents();
    }
    showSheetCells();
    m_status->setText((killOnly() ? tr("%1 kill icons put on the sheet: arrange them, then Save sprite.").arg(added)
                                  : tr("%1 weapons put on the sheet: arrange them, then Save sprite.").arg(added)) +
                      (failed.isEmpty() ? QString() : QLatin1Char(' ') + tr("Not put on: %1").arg(failed.join(QStringLiteral(", ")))));
    return added;
}
