// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "ModelViewerWindow.h"

#include "core/QCFile.h"
#include "utils/Bmp.h"
#include "ui/dialogs/SettingsDialog.h"
#include "ui/dialogs/SourceLineDialog.h"
#include "core/SpriteLoader.h"
#include "core/VortigauntLog.h"
#include "core/mdl/StudioModel.h"
#include "core/mdl/StudioSimplify.h"
#include "core/mdl/StudioSplit.h"
#include "core/mdl/StudioRigCheck.h"
#include "utils/FileIO.h"
#include "ui/StudioOptions.h"
#include "ui/widgets/UvMapEditor.h"
#ifdef ENABLE_AUTORIG
#include "core/autorig/RigCompare.h"
#endif

#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QCloseEvent>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QSoundEffect>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QScrollArea>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPen>
#include <QSplitter>
#include <QStackedWidget>
#include <QProxyStyle>
#include <QStyle>
#include <QStyleFactory>
#include <QTabBar>
#include <QThread>
#include <QTimer>
#include <QUndoCommand>
#include <QUndoGroup>
#include <QUndoStack>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <numeric>

namespace
{
constexpr int kPanelHeight = 200;
constexpr int kLayoutVersion = 1;
const char* const kLayoutKey = "ModelViewer/layout";
const char* const kDisplayKey = "ModelViewer/display";
constexpr quint32 kLayoutMagic = 0x564C4159;  // "VLAY": docks, split, window
constexpr int kLayoutSaveMs = 1000;
constexpr int kReduceDelayMs = 120;
// MAXSTUDIOVERTS and MAXSTUDIOTRIANGLES of studiomdl
constexpr int kMaxStudioVertices = 2048;
constexpr int kMaxStudioTriangles = 20000;
constexpr int kBlendSteps = 100;
constexpr int kControllerSteps = 200;
constexpr int kSpeedSteps = 100;  // slider steps for 1x
constexpr int kFrameSteps = 100;  // slider steps for one frame
constexpr int kRefreshMs = 16;  // timeline refresh interval
constexpr double kDefaultFov[3] = { 65.0, 74.0, 65.0 };
constexpr int kCameras[3] = { StudioModelView::ArcBall, StudioModelView::FirstPerson, StudioModelView::FreeLook };

// model flags, in bit order
const char* const kModelFlags[] = { QT_TRANSLATE_NOOP("ModelViewerWindow", "Rocket Trail"),   QT_TRANSLATE_NOOP("ModelViewerWindow", "Grenade Smoke"),
                                    QT_TRANSLATE_NOOP("ModelViewerWindow", "Gib Blood"),      QT_TRANSLATE_NOOP("ModelViewerWindow", "Model Rotate"),
                                    QT_TRANSLATE_NOOP("ModelViewerWindow", "Green Trail"),    QT_TRANSLATE_NOOP("ModelViewerWindow", "Zombie Blood"),
                                    QT_TRANSLATE_NOOP("ModelViewerWindow", "Orange Trail"),   QT_TRANSLATE_NOOP("ModelViewerWindow", "Purple Trail"),
                                    QT_TRANSLATE_NOOP("ModelViewerWindow", "No Shade Light"), QT_TRANSLATE_NOOP("ModelViewerWindow", "Hitbox Collision"),
                                    QT_TRANSLATE_NOOP("ModelViewerWindow", "Force Skylight") };

constexpr int kMouthSteps = 100;  // loudness samples per second

std::vector<float> mouthLevels(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const QByteArray bytes = file.readAll();
    if (bytes.size() < 12 || !bytes.startsWith("RIFF") || bytes.mid(8, 4) != "WAVE") return {};
    auto u16 = [&bytes](qsizetype at) { return static_cast<quint16>(static_cast<quint8>(bytes[at]) | static_cast<quint8>(bytes[at + 1]) << 8); };
    auto u32 = [&u16](qsizetype at) { return static_cast<quint32>(u16(at)) | static_cast<quint32>(u16(at + 2)) << 16; };
    int format = 0, channels = 0, rate = 0, bits = 0;
    qsizetype data = -1, dataSize = 0;
    for (qsizetype at = 12; at + 8 <= bytes.size();)
    {
        const QByteArray id = bytes.mid(at, 4);
        const qsizetype size = static_cast<qsizetype>(u32(at + 4));
        if (id == "fmt " && size >= 16 && at + 24 <= bytes.size())
        {
            format = u16(at + 8);
            channels = u16(at + 10);
            rate = static_cast<int>(u32(at + 12));
            bits = u16(at + 22);
        }
        else if (id == "data")
        {
            data = at + 8;
            dataSize = std::min(size, bytes.size() - data);
        }
        at += 8 + size + (size & 1);
    }
    if (format != 1 || channels < 1 || rate <= 0 || (bits != 8 && bits != 16) || data < 0) return {};
    const int frameBytes = channels * bits / 8;
    const qsizetype frames = dataSize / frameBytes;
    const qsizetype step = std::max<qsizetype>(1, rate / kMouthSteps);
    std::vector<float> levels;
    for (qsizetype first = 0; first < frames; first += step)
    {
        double sum = 0.0;
        const qsizetype last = std::min(frames, first + step);
        for (qsizetype f = first; f < last; ++f)
        {
            const qsizetype at = data + f * frameBytes;
            sum += bits == 8 ? std::abs(static_cast<quint8>(bytes[at]) - 128) : std::abs(static_cast<qint16>(u16(at))) / 256.0;
        }
        levels.push_back(static_cast<float>(std::min(1.0, sum / static_cast<double>(last - first) / 64.0)));
    }
    return levels;
}

void readOnly(QAbstractSpinBox* spin)
{
    spin->setReadOnly(true);
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
}

// placeholder control
void unavailable(QWidget* widget)
{
    widget->setEnabled(false);
}

QDoubleSpinBox* doubleSpin(double low, double high, int decimals = 2)
{
    auto* spin = new QDoubleSpinBox();
    spin->setRange(low, high);
    spin->setDecimals(decimals);
    return spin;
}

QFrame* separator()
{
    auto* line = new QFrame();
    line->setFrameShape(QFrame::VLine);
    line->setFrameShadow(QFrame::Sunken);
    return line;
}

QLabel* number()
{
    auto* label = new QLabel(QStringLiteral("0"));
    label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return label;
}

// name followed by its index
QString indexed(const std::string& name, int index)
{
    return QStringLiteral("%1 (%2)").arg(QString::fromStdString(name)).arg(index);
}

// compact margins to fit the panels under the view
void tighten(QWidget* panel)
{
    if (QLayout* top = panel->layout())
        top->setContentsMargins(4, 4, 4, 4);
    for (QLayout* layout : panel->findChildren<QLayout*>())
        layout->setSpacing(3);
    for (QGroupBox* box : panel->findChildren<QGroupBox*>())
        if (QLayout* inner = box->layout()) inner->setContentsMargins(4, 4, 4, 4);
}

template <typename List, typename Name>
void fillCombo(QComboBox* combo, const List& items, Name name)
{
    for (size_t i = 0; i < items.size(); ++i) combo->addItem(name(i));
}

QString qcNumber(float value)
{
    return QString::number(value, 'f', 6).remove(QRegularExpression(QStringLiteral("\\.?0+$")));
}

// set while filling panels so their changes are not taken as edits
struct Filling
{
    explicit Filling(bool& flag) : flag(flag), was(flag) { flag = true; }
    ~Filling() { flag = was; }
    bool& flag;
    bool was;
};

// set only if different, so the cursor stays
void showText(QLineEdit* edit, const QString& text)
{
    if (edit->text() != text) edit->setText(text);
}

}

bool ModelViewerWindow::textureFromImage(const QImage& source, StudioTexture& texture)
{
    if (source.isNull()) return false;
    const QImage image = source.format() == QImage::Format_Indexed8 ? source : source.convertToFormat(QImage::Format_Indexed8, Qt::ThresholdDither);
    const QList<QRgb> colours = image.colorTable();
    if (colours.isEmpty() || colours.size() > 256) return false;
    texture.width = image.width();
    texture.height = image.height();
    texture.pixels.resize(static_cast<size_t>(image.width()) * image.height());
    for (int y = 0; y < image.height(); ++y)
        std::copy_n(image.constScanLine(y), image.width(), texture.pixels.begin() + static_cast<size_t>(y) * image.width());
    texture.palette.assign(768, 0);
    for (int i = 0; i < colours.size(); ++i)
    {
        texture.palette[i * 3] = static_cast<uint8_t>(qRed(colours[i]));
        texture.palette[i * 3 + 1] = static_cast<uint8_t>(qGreen(colours[i]));
        texture.palette[i * 3 + 2] = static_cast<uint8_t>(qBlue(colours[i]));
    }
    return true;
}

namespace
{
// the panel tabs as the style draws them, with less room beside the name
class TightTabStyle : public QProxyStyle
{
public:
    explicit TightTabStyle(QStyle* base) : QProxyStyle(base) {}
    int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override
    {
        const int value = QProxyStyle::pixelMetric(metric, option, widget);
        return metric == PM_TabBarTabHSpace ? value / 2 : value;
    }
};

QString textureLabel(const StudioTexture& texture)
{
    return QStringLiteral("%1 (%2 x %3)").arg(QString::fromStdString(texture.name)).arg(texture.width).arg(texture.height);
}

QStringList modelPaths(const QMimeData* mime)
{
    QStringList paths;
    if (!mime->hasUrls()) return paths;
    for (const QUrl& url : mime->urls())
    {
        const QString suffix = QFileInfo(url.toLocalFile()).suffix();
        if (url.isLocalFile() && (suffix.compare(QLatin1String("mdl"), Qt::CaseInsensitive) == 0 || suffix.compare(QLatin1String("smd"), Qt::CaseInsensitive) == 0 ||
                                  suffix.compare(QLatin1String("qc"), Qt::CaseInsensitive) == 0))
            paths << url.toLocalFile();
    }
    return paths;
}
}

// undo step: the model before and after
class ModelEdit : public QUndoCommand
{
public:
    ModelEdit(ModelViewerWindow* window, QUndoStack* stack, const QString& text, const QString& key, std::shared_ptr<StudioModel> before,
              std::shared_ptr<StudioModel> after)
        : QUndoCommand(text), m_window(window), m_stack(stack), m_key(key), m_before(std::move(before)), m_after(std::move(after))
    {
    }
    void redo() override { m_window->setModel(m_stack, m_after); }
    void undo() override { m_window->setModel(m_stack, m_before); }
    int id() const override { return m_key.isEmpty() ? -1 : 1; }
    bool mergeWith(const QUndoCommand* other) override
    {
        // spin box steps merge into one change
        const auto* next = static_cast<const ModelEdit*>(other);
        if (next->m_key != m_key) return false;
        m_after = next->m_after;
        return true;
    }

private:
    ModelViewerWindow* m_window;
    QUndoStack* m_stack;
    QString m_key;
    std::shared_ptr<StudioModel> m_before, m_after;
};

void ModelViewerWindow::VectorEdit::set(const aiVector3D& value) const
{
    const float values[3] = { value.x, value.y, value.z };
    for (int i = 0; i < 3; ++i)
    {
        const QSignalBlocker block(axis[i]);
        axis[i]->setValue(values[i]);
    }
}

aiVector3D ModelViewerWindow::VectorEdit::value() const
{
    return aiVector3D(static_cast<float>(axis[0]->value()), static_cast<float>(axis[1]->value()), static_cast<float>(axis[2]->value()));
}

ModelViewerWindow::VectorEdit ModelViewerWindow::vectorEdit(bool editable, double range)
{
    VectorEdit edit;
    edit.widget = new QWidget();
    auto* layout = new QHBoxLayout(edit.widget);
    layout->setContentsMargins(0, 0, 0, 0);
    const char* names[] = { "X", "Y", "Z" };
    for (int i = 0; i < 3; ++i)
    {
        layout->addWidget(new QLabel(QLatin1String(names[i])));
        edit.axis[i] = doubleSpin(-range, range);
        if (!editable) readOnly(edit.axis[i]);
        layout->addWidget(edit.axis[i], 1);
    }
    return edit;
}

ModelViewerWindow::ModelViewerWindow(QWidget* parent)
    : QMainWindow(parent, Qt::Window)
{
    resize(1200, 850);
    setAcceptDrops(true);
    auto* central = new QWidget();
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_tabs = new QTabBar();
    m_tabs->setObjectName(QStringLiteral("tabs"));
    m_tabs->setTabsClosable(true);
    m_tabs->setExpanding(false);
    m_tabs->setDocumentMode(true);
    layout->addWidget(m_tabs);

    m_edit = new QMainWindow();
    m_edit->setWindowFlags(Qt::Widget);
    m_edit->setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowTabbedDocks);
    m_edit->setTabPosition(Qt::BottomDockWidgetArea, QTabWidget::North);
    m_edit->setDocumentMode(true);
    m_edit->setCentralWidget(buildView());
    layout->addWidget(m_edit, 1);
    layout->addWidget(buildTimeline());
    setCentralWidget(central);

    buildMenus();
    QDockWidget* first = addPanel(QT_TR_NOOP("Cameras"), buildCameras());
    addPanel(QT_TR_NOOP("Scene"), buildScene(), first);
    m_displayDock = addPanel(QT_TR_NOOP("Model Display"), buildDisplay(), first);
    addPanel(QT_TR_NOOP("Sequences"), buildSequences(), first);
    addPanel(QT_TR_NOOP("Body Parts"), buildBody(), first);
    m_texturesDock = addPanel(QT_TR_NOOP("Textures"), buildTextures(), first);
    m_uvDock = addPanel(QT_TR_NOOP("UV Map"), buildUvMap(), first);
    addPanel(QT_TR_NOOP("Polygon Reduction"), buildReduce(), first);
    addPanel(QT_TR_NOOP("Model Data"), buildModelData(), first);
    addPanel(QT_TR_NOOP("Bones"), buildBones(), first);
    addPanel(QT_TR_NOOP("Bone Controllers"), buildControllers(), first);
    addPanel(QT_TR_NOOP("Attachments"), buildAttachments(), first);
    addPanel(QT_TR_NOOP("Hitboxes"), buildHitboxes(), first);
    addPanel(QT_TR_NOOP("Rig"), buildRig(), first);
    addPanel(QT_TR_NOOP("Transformation"), buildTransform(), first);
    addPanel(QT_TR_NOOP("Console"), buildConsole(), first, true);
    m_displayDock->raise();
    m_edit->resizeDocks({ first }, { kPanelHeight }, Qt::Vertical);
    fitPanelTabs();
    m_defaultLayout = m_edit->saveState(kLayoutVersion);
    // a layout change is written a moment later, so it is kept however the program ends
    m_layoutSave = new QTimer(this);
    m_layoutSave->setSingleShot(true);
    m_layoutSave->setInterval(kLayoutSaveMs);
    connect(m_layoutSave, &QTimer::timeout, this, &ModelViewerWindow::saveLayout);
    connect(m_viewSplit, &QSplitter::splitterMoved, m_layoutSave, qOverload<>(&QTimer::start));
    for (QDockWidget* dock : m_edit->findChildren<QDockWidget*>())
    {
        connect(dock, &QDockWidget::dockLocationChanged, m_layoutSave, qOverload<>(&QTimer::start));
        connect(dock, &QDockWidget::topLevelChanged, m_layoutSave, qOverload<>(&QTimer::start));
        // a new group of tabs gets a tab bar of its own once the move is done
        connect(dock, &QDockWidget::dockLocationChanged, this, [this]() { QTimer::singleShot(0, this, &ModelViewerWindow::fitPanelTabs); });
        connect(dock, &QDockWidget::topLevelChanged, this, [this]() { QTimer::singleShot(0, this, &ModelViewerWindow::fitPanelTabs); });
        connect(dock, &QDockWidget::visibilityChanged, m_layoutSave, qOverload<>(&QTimer::start));
    }
    connect(m_texturesDock, &QDockWidget::visibilityChanged, this, [this](bool visible) { m_sceneTabs->setCurrentIndex(visible ? 1 : 0); });
    connect(m_uvDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        m_uvEditor->setVisible(visible);
        if (visible)
        {
            m_sceneTabs->setCurrentIndex(0);
            showUvMap();
        }
    });

    connect(m_tabs, &QTabBar::currentChanged, this, &ModelViewerWindow::showAsset);
    connect(m_tabs, &QTabBar::tabCloseRequested, this, &ModelViewerWindow::closeAsset);
    auto* timer = new QTimer(this);
    timer->setInterval(kRefreshMs);
    timer->setTimerType(Qt::PreciseTimer);
    connect(timer, &QTimer::timeout, this, &ModelViewerWindow::refresh);
    timer->start();
    connectEdits();
    applyCamera();
    applyDisplay();
    showAsset(-1);
}

ModelViewerWindow::~ModelViewerWindow()
{
    saveLayout();
}

void ModelViewerWindow::saveLayout()
{
    // only a layout that was loaded is written back
    if (!m_layoutRestored || m_restoringLayout) return;
    QSettings settings(QStringLiteral("Vortigaunt"), QStringLiteral("VortigauntTool"));
    settings.setValue(QLatin1String(kLayoutKey), layoutState());
    QString checks;
    for (QCheckBox* box : rememberedChecks()) checks += box->isChecked() ? QLatin1Char('1') : QLatin1Char('0');
    settings.setValue(QLatin1String(kDisplayKey), QVariantList{ checks, m_modeCombo->currentIndex(), m_opacitySlider->value(), m_aspectWidth->value(), m_aspectHeight->value() });
}

std::vector<QCheckBox*> ModelViewerWindow::rememberedChecks() const
{
    std::vector<QCheckBox*> boxes;
    for (const auto& [box, member] : m_displayChecks) boxes.push_back(box);
    for (QCheckBox* box : { m_showGround, m_mirrorGround, m_showBackground, m_showUv, m_overlayUv, m_smoothUv }) boxes.push_back(box);
    return boxes;
}

void ModelViewerWindow::restoreDisplay()
{
    const QVariantList kept = QSettings(QStringLiteral("Vortigaunt"), QStringLiteral("VortigauntTool")).value(QLatin1String(kDisplayKey)).toList();
    if (kept.size() != 5) return;
    const QString checks = kept[0].toString();
    const std::vector<QCheckBox*> boxes = rememberedChecks();
    // a list from another version is skipped
    if (checks.size() == static_cast<int>(boxes.size()))
        for (size_t i = 0; i < boxes.size(); ++i) boxes[i]->setChecked(checks[static_cast<int>(i)] == QLatin1Char('1'));
    m_modeCombo->setCurrentIndex(std::clamp(kept[1].toInt(), 0, m_modeCombo->count() - 1));
    m_opacitySlider->setValue(kept[2].toInt());
    m_aspectWidth->setValue(kept[3].toInt());
    m_aspectHeight->setValue(kept[4].toInt());
}

QByteArray ModelViewerWindow::layoutState() const
{
    QByteArray state;
    QDataStream out(&state, QIODevice::WriteOnly);
    out << kLayoutMagic << m_edit->saveState(kLayoutVersion) << m_viewSplit->saveState() << (isWindow() ? saveGeometry() : QByteArray());
    return state;
}

bool ModelViewerWindow::restoreLayout(const QByteArray& state)
{
    QDataStream in(state);
    quint32 magic = 0;
    QByteArray docks, split, geometry;
    in >> magic;
    // a layout saved before the split and the window were kept is the dock state alone
    if (magic == kLayoutMagic)
        in >> docks >> split >> geometry;
    else
        docks = state;
    if (in.status() != QDataStream::Ok && magic == kLayoutMagic)
        return false;
    m_restoringLayout = true;
    const bool restored = m_edit->restoreState(docks, kLayoutVersion);
    if (!split.isEmpty())
        m_viewSplit->restoreState(split);
    if (!geometry.isEmpty() && isWindow())
        restoreGeometry(geometry);
    m_restoringLayout = false;
    fitPanelTabs();
    return restored;
}

void ModelViewerWindow::fitPanelTabs()
{
    // Fusion as the program's theme, with half the room beside the name
    if (!m_tabStyle)
    {
        m_tabStyle = new TightTabStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        m_tabStyle->setParent(this);
    }
    for (QTabBar* bar : m_edit->findChildren<QTabBar*>(Qt::FindDirectChildrenOnly))
    {
        if (bar->style() != m_tabStyle) bar->setStyle(m_tabStyle);
        bar->setElideMode(Qt::ElideNone);
        bar->setUsesScrollButtons(true);
    }
}

void ModelViewerWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::StyleChange && m_edit) fitPanelTabs();
}

void ModelViewerWindow::resetLayout()
{
    m_edit->restoreState(m_defaultLayout, kLayoutVersion);
    for (QDockWidget* dock : m_edit->findChildren<QDockWidget*>()) dock->show();
    m_displayDock->raise();
}

void ModelViewerWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    if (m_layoutRestored || !m_remembersLayout || window()->testAttribute(Qt::WA_DontShowOnScreen))
        return;
    m_layoutRestored = true;
    const QByteArray kept = QSettings(QStringLiteral("Vortigaunt"), QStringLiteral("VortigauntTool")).value(QLatin1String(kLayoutKey)).toByteArray();
    if (!kept.isEmpty())
        restoreLayout(kept);
    restoreDisplay();
}

QDockWidget* ModelViewerWindow::addPanel(const char* title, QWidget* panel, QDockWidget* tabWith, bool fill)
{
    auto* dock = new QDockWidget(tr(title), m_edit);
    dock->setObjectName(QLatin1String(title));
    tighten(panel);
    if (!fill)
    {
        // sized to its controls, filling downward
        auto* packed = new QWidget();
        auto* row = new QHBoxLayout(packed);
        row->setContentsMargins(0, 0, 0, 0);
        row->addWidget(panel);
        row->addStretch(1);
        panel = packed;
    }
    dock->setWidget(panel);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
    m_edit->addDockWidget(Qt::BottomDockWidgetArea, dock, Qt::Horizontal);
    if (tabWith)
        m_edit->tabifyDockWidget(tabWith, dock);
    // docked elsewhere: the area shrinks to fit; at a side, parts stack vertically
    QWidget* inner = dock->widget() != panel ? panel : nullptr;
    connect(dock, &QDockWidget::dockLocationChanged, this, [this, dock, inner](Qt::DockWidgetArea area) {
        const bool column = area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea;
        for (QWidget* widget : { dock->widget(), inner })
            if (auto* box = widget ? qobject_cast<QBoxLayout*>(widget->layout()) : nullptr)
                box->setDirection(column ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        // a restored layout keeps its sizes
        if (m_restoringLayout)
            return;
        if (area == Qt::LeftDockWidgetArea || area == Qt::RightDockWidgetArea)
            m_edit->resizeDocks({ dock }, { 1 }, Qt::Horizontal);
        else if (area != Qt::NoDockWidgetArea)
            m_edit->resizeDocks({ dock }, { 1 }, Qt::Vertical);
    });
    m_panelMenu->addAction(dock->toggleViewAction());
    return dock;
}

QWidget* ModelViewerWindow::buildView()
{
    auto* area = new QWidget();
    auto* layout = new QVBoxLayout(area);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_sceneStack = new QStackedWidget();
    m_view = new StudioModelView();
    m_view->placeholder = tr("Open a model.");
    m_view->setHoldUnlooped(true);
    // the UV editor sits beside the 3D view while the UV Map panel is open
    auto* split = new QSplitter(Qt::Horizontal);
    m_viewSplit = split;
    m_uvEditor = new UvMapEditor();
    m_uvEditor->setObjectName(QStringLiteral("uvEditor"));
    m_uvEditor->hide();
    split->addWidget(m_uvEditor);
    split->addWidget(m_view);
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    m_sceneStack->addWidget(split);
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    m_textureImage = new QLabel();
    m_textureImage->setObjectName(QStringLiteral("textureImage"));
    m_textureImage->setAlignment(Qt::AlignCenter);
    scroll->setWidget(m_textureImage);
    m_sceneStack->addWidget(scroll);
    layout->addWidget(m_sceneStack, 1);

    m_controlsBar = new QWidget();
    auto* bar = new QHBoxLayout(m_controlsBar);
    bar->setContentsMargins(6, 2, 6, 2);
    bar->addWidget(new QLabel(tr("FPS:")));
    // fixed widths: a resizing label relayouts and repaints the window
    m_fpsLabel = number();
    m_fpsLabel->setFixedWidth(m_fpsLabel->fontMetrics().horizontalAdvance(QStringLiteral("00000")));
    bar->addWidget(m_fpsLabel);
    bar->addWidget(separator());
    bar->addWidget(new QLabel(tr("Drawn Polygons:")));
    m_polygonsLabel = number();
    m_polygonsLabel->setFixedWidth(m_polygonsLabel->fontMetrics().horizontalAdvance(QStringLiteral("00000000")));
    bar->addWidget(m_polygonsLabel);
    bar->addWidget(separator());
    m_sceneTabs = new QTabBar();
    m_sceneTabs->setObjectName(QStringLiteral("scenes"));
    m_sceneTabs->setDrawBase(false);
    m_sceneTabs->addTab(tr("Scene"));
    m_sceneTabs->addTab(tr("Texture"));
    bar->addWidget(m_sceneTabs);
    bar->addWidget(new QLabel(tr("Pose")));
    m_poseCombo = new QComboBox();
    m_poseCombo->setObjectName(QStringLiteral("pose"));
    m_poseCombo->addItems({ tr("Sequences"), tr("Skeleton") });
    bar->addWidget(m_poseCombo);
    bar->addStretch(1);
    layout->addWidget(m_controlsBar);

    connect(m_sceneTabs, &QTabBar::currentChanged, this, [this](int scene) {
        m_sceneStack->setCurrentIndex(scene);
        showTexture();
    });
    connect(m_poseCombo, &QComboBox::currentIndexChanged, this, [this](int pose) { m_view->setRestPose(0, pose == 1); });
    return area;
}

QWidget* ModelViewerWindow::buildTimeline()
{
    m_timeline = new QWidget();
    m_timeline->setObjectName(QStringLiteral("timeline"));
    auto* row = new QHBoxLayout(m_timeline);
    row->setContentsMargins(4, 2, 4, 4);

    auto* frameBox = new QGroupBox();
    auto* frameRow = new QHBoxLayout(frameBox);
    m_frameSlider = new QSlider(Qt::Horizontal);
    m_frameSlider->setObjectName(QStringLiteral("frame"));
    frameRow->addWidget(m_frameSlider, 1);
    frameRow->addWidget(new QLabel(tr("Frame")));
    m_frameSpin = doubleSpin(0.0, 100.0);
    frameRow->addWidget(m_frameSpin);
    row->addWidget(frameBox, 1);

    auto* controlsBox = new QGroupBox();
    auto* controlsRow = new QHBoxLayout(controlsBox);
    auto button = [this, controlsRow](QStyle::StandardPixmap icon, const QString& tip) {
        auto* pushed = new QPushButton(style()->standardIcon(icon), QString());
        pushed->setToolTip(tip);
        controlsRow->addWidget(pushed);
        return pushed;
    };
    QPushButton* restart = button(QStyle::SP_BrowserReload, tr("Restart Sequence"));
    QPushButton* previous = button(QStyle::SP_ArrowLeft, tr("Previous Frame"));
    QPushButton* earlier = button(QStyle::SP_MediaSeekBackward, tr("Skip 5 Frames Earlier"));
    m_playButton = button(QStyle::SP_MediaPause, tr("Play/Pause"));
    m_playButton->setObjectName(QStringLiteral("play"));
    m_playButton->setCheckable(true);
    m_playButton->setChecked(true);
    QPushButton* later = button(QStyle::SP_MediaSeekForward, tr("Skip 5 Frames Later"));
    QPushButton* next = button(QStyle::SP_ArrowRight, tr("Next Frame"));
    row->addWidget(controlsBox);

    auto* speedBox = new QGroupBox();
    auto* speedRow = new QHBoxLayout(speedBox);
    speedRow->addWidget(new QLabel(tr("Speed")));
    m_speedSlider = new QSlider(Qt::Horizontal);
    m_speedSlider->setRange(0, 10 * kSpeedSteps);
    m_speedSlider->setValue(kSpeedSteps);
    m_speedSlider->setFixedWidth(120);
    speedRow->addWidget(m_speedSlider);
    m_speedSpin = doubleSpin(0.0, 10.0);
    m_speedSpin->setSingleStep(0.1);
    m_speedSpin->setValue(1.0);
    speedRow->addWidget(m_speedSpin);
    row->addWidget(speedBox);

    connect(restart, &QPushButton::clicked, this, [this]() {
        m_view->setFramePosition(0.0f);
        refresh();
    });
    connect(previous, &QPushButton::clicked, this, [this]() { stepFrames(-1); });
    connect(earlier, &QPushButton::clicked, this, [this]() { stepFrames(-5); });
    connect(later, &QPushButton::clicked, this, [this]() { stepFrames(5); });
    connect(next, &QPushButton::clicked, this, [this]() { stepFrames(1); });
    connect(m_playButton, &QPushButton::toggled, this, [this](bool playing) {
        m_view->setPlaying(playing);
        m_playButton->setIcon(style()->standardIcon(playing ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
    });
    connect(m_frameSlider, &QSlider::sliderPressed, this, [this]() { m_playButton->setChecked(false); });
    connect(m_frameSlider, &QSlider::valueChanged, this, [this](int steps) {
        if (m_frameSlider->isSliderDown()) m_view->setFramePosition(steps / static_cast<float>(kFrameSteps));
    });
    connect(m_frameSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double frame) {
        m_playButton->setChecked(false);
        m_view->setFramePosition(static_cast<float>(frame));
    });
    connect(m_speedSlider, &QSlider::valueChanged, this, [this](int steps) { m_speedSpin->setValue(steps / static_cast<double>(kSpeedSteps)); });
    connect(m_speedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double speed) {
        const QSignalBlocker block(m_speedSlider);
        m_speedSlider->setValue(static_cast<int>(std::lround(speed * kSpeedSteps)));
        m_view->setSpeed(static_cast<float>(speed));
    });
    return m_timeline;
}

void ModelViewerWindow::buildMenus()
{
    QMenu* file = menuBar()->addMenu(tr("File"));
    file->addAction(tr("Load..."), QKeySequence::Open, this, &ModelViewerWindow::openFiles);
    QAction* addSmd = file->addAction(tr("Add SMD To This Model..."), this, [this]() {
        const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Add SMD To This Model"), QString(), tr("SMD files (*.smd)"));
        if (!paths.isEmpty()) addSmds(paths);
    });
    addSmd->setToolTip(tr("A reference Rigged SMD for v_ models"));
    file->addAction(tr("Save"), QKeySequence::Save, this, &ModelViewerWindow::saveCurrent);
    file->addAction(tr("Save As..."), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S), this, &ModelViewerWindow::saveCurrentAs);
    file->addAction(tr("Close"), QKeySequence(Qt::CTRL | Qt::Key_W), this, [this]() {
        if (m_current >= 0) closeAsset(m_current);
    });
    file->addAction(tr("Close All"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_W), this, [this]() {
        while (!m_assets.empty()) closeAsset(0);
    });
    file->addSeparator();
    file->addAction(tr("Take Screenshot..."), QKeySequence(Qt::Key_F10), this, &ModelViewerWindow::saveScreenshot);

    QMenu* editMenu = menuBar()->addMenu(tr("Edit"));
    m_undoGroup = new QUndoGroup(this);
    QAction* undo = m_undoGroup->createUndoAction(this, tr("Undo"));
    undo->setObjectName(QStringLiteral("undo"));
    undo->setShortcut(QKeySequence::Undo);
    QAction* redo = m_undoGroup->createRedoAction(this, tr("Redo"));
    redo->setObjectName(QStringLiteral("redo"));
    redo->setShortcut(QKeySequence::Redo);
    editMenu->addAction(undo);
    editMenu->addAction(redo);
    editMenu->addSeparator();
    QAction* nameUnnamed = editMenu->addAction(tr("Name Unnamed Parts"), this, &ModelViewerWindow::nameUnnamed);
    nameUnnamed->setObjectName(QStringLiteral("nameUnnamed"));
    nameUnnamed->setToolTip(tr("Gives bones, sequences, textures, body parts and submodels without a name a made-up one"));

    QMenu* menu = menuBar()->addMenu(tr("Asset"));
    m_panelMenu = menu->addMenu(tr("Dock Widgets"));
    menu->addAction(tr("Reset Dock Widgets"), this, &ModelViewerWindow::resetLayout);
    QAction* controls = menu->addAction(tr("Show Controls Bar"));
    controls->setCheckable(true);
    controls->setChecked(true);
    connect(controls, &QAction::toggled, this, [this](bool shown) { m_controlsBar->setVisible(shown); });
    QAction* timeline = menu->addAction(tr("Show Timeline"));
    timeline->setCheckable(true);
    timeline->setChecked(true);
    connect(timeline, &QAction::toggled, this, [this](bool shown) { m_timeline->setVisible(shown); });
    menu->addSeparator();
    auto turnCamera = [this](int step) { m_cameraCombo->setCurrentIndex((m_cameraCombo->currentIndex() + step + m_cameraCombo->count()) % m_cameraCombo->count()); };
    menu->addAction(tr("Previous Camera"), this, [turnCamera]() { turnCamera(-1); });
    menu->addAction(tr("Next Camera"), this, [turnCamera]() { turnCamera(1); });
    menu->addSeparator();
    QMenu* center = menu->addMenu(tr("Center View"));
    center->addAction(tr("Center On Positive X"), this, [this]() { centerOn(0.0f, 0.0f); });
    center->addAction(tr("Center On Negative X"), this, [this]() { centerOn(180.0f, 0.0f); });
    center->addAction(tr("Center On Positive Y"), this, [this]() { centerOn(90.0f, 0.0f); });
    center->addAction(tr("Center On Negative Y"), this, [this]() { centerOn(270.0f, 0.0f); });
    center->addAction(tr("Center On Positive Z"), this, [this]() { centerOn(0.0f, 89.0f); });
    center->addAction(tr("Center On Negative Z"), this, [this]() { centerOn(0.0f, -89.0f); });
    menu->addAction(tr("Save View"), this, [this]() {
        m_savedPlace = m_view->viewPlace();
        m_hasSavedPlace = true;
    });
    menu->addAction(tr("Restore View"), this, [this]() {
        if (m_hasSavedPlace) m_view->setViewPlace(m_savedPlace);
    });
    menu->addAction(tr("Copy Camera"), this, &ModelViewerWindow::copyCamera);
    menu->addAction(tr("Paste Camera"), this, &ModelViewerWindow::pasteCamera);
    menu->addSeparator();
    m_firstPersonViewModels = menu->addAction(tr("First Person Camera For View Models"));
    m_firstPersonViewModels->setCheckable(true);
    m_firstPersonViewModels->setChecked(true);
    menu->addSeparator();
    menu->addAction(tr("Dump Model Info..."), this, &ModelViewerWindow::dumpInfo);

    QMenu* audio = menuBar()->addMenu(tr("Audio"));
    m_playSounds = audio->addAction(tr("Play Sounds"));
    m_playSounds->setObjectName(QStringLiteral("playSounds"));
    m_playSounds->setCheckable(true);
    m_playSounds->setChecked(true);
    m_moveMouth = audio->addAction(tr("Move Mouth With Sounds"));
    m_moveMouth->setObjectName(QStringLiteral("moveMouth"));
    m_moveMouth->setToolTip(tr("A playing sound opens the model's mouth controller as loud as it is"));
    m_moveMouth->setCheckable(true);
    m_moveMouth->setChecked(true);
    connect(m_moveMouth, &QAction::toggled, this, [this](bool on) {
        if (!on) stopMouth();
    });

    QMenu* compile = menuBar()->addMenu(tr("Compile"));
    m_compileAction = compile->addAction(tr("Compile Model..."), this, [this]() { compileModel(); });
    m_compileAction->setObjectName(QStringLiteral("compileModel"));
    m_compileAction->setToolTip(tr("Compiles the shown SMD or QC model with studiomdl and opens the result"));
    m_watchAction = compile->addAction(tr("Recompile When Files Change"));
    m_watchAction->setObjectName(QStringLiteral("watchSources"));
    m_watchAction->setCheckable(true);
    m_watchAction->setToolTip(tr("After a compile, compiles the QC again whenever it, its SMDs or its textures are saved, and shows the new model"));
    m_watcher = new QFileSystemWatcher(this);
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(700);
    // editors write a file in several steps: the compile waits until it has been quiet a moment
    connect(m_watcher, &QFileSystemWatcher::fileChanged, m_watchTimer, qOverload<>(&QTimer::start));
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, m_watchTimer, qOverload<>(&QTimer::start));
    connect(m_watchTimer, &QTimer::timeout, this, [this]() {
        if (!m_watchAction->isChecked() || m_watchedQc.isEmpty() || !sourcesChanged()) return;
        if (m_compiling)
        {
            m_compileAgain = true;
            return;
        }
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("Sources of %1 changed").arg(QFileInfo(m_watchedQc).fileName()));
        compileQc(m_watchedQc);
    });
    connect(m_watchAction, &QAction::toggled, this, [this](bool on) {
        if (on && !m_watchedQc.isEmpty())
            watchSources(m_watchedQc);
        else if (!on && m_watcher)
        {
            const QStringList files = m_watcher->files(), folders = m_watcher->directories();
            if (!files.isEmpty()) m_watcher->removePaths(files);
            if (!folders.isEmpty()) m_watcher->removePaths(folders);
        }
    });
    // only an SMD or QC model is compiled, one at a time
    connect(compile, &QMenu::aboutToShow, this, [this]() {
        const Asset* shown = asset();
        m_compileAction->setEnabled(!m_compiling && shown && shown->model->IsPreview());
    });
}

bool ModelViewerWindow::compileModel(const QString& modelPath)
{
    const Asset* shown = asset();
    if (m_compiling || !shown || !shown->model->IsPreview())
    {
        if (shown && !shown->model->IsPreview()) VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Only a model opened from SMD or QC files is compiled"));
        return false;
    }
    const QString studiomdl = SettingsDialog::getStudioMdlPath();
    if (studiomdl.isEmpty() || !QFileInfo(studiomdl).isFile())
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: studiomdl was not found. Set its location in Settings."));
        return false;
    }
    QString qc;
    if (shown->model->IsQcPreview())
    {
        qc = shown->path;
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("^3%1 is compiled as it is on disk. changes made in the viewer are not in it").arg(QFileInfo(qc).fileName()));
    }
    else
    {
        const QFileInfo first(shown->path);
        QString target = modelPath;
        if (target.isEmpty())
            target = QFileDialog::getSaveFileName(this, tr("Compile Model"), first.dir().filePath(first.completeBaseName() + QStringLiteral(".mdl")), tr("Studio models (*.mdl)"));
        if (target.isEmpty()) return false;
        target = QFileInfo(target).absoluteFilePath();
        qc = first.dir().filePath(QFileInfo(target).completeBaseName() + QStringLiteral("_compile.qc"));
        const QString textures = QFileInfo(target).completeBaseName() + QStringLiteral("_textures");
        first.dir().mkpath(textures);
        QStringList missing;
        for (const StudioTexture& texture : shown->model->textures)
        {
            bool found = false;
            for (const std::string& folder : shown->model->SourceFolders())
                found = found || QFileInfo::exists(QDir(QString::fromStdString(folder)).filePath(QString::fromStdString(texture.name)));
            if (!found) missing << QString::fromStdString(texture.name);
            const QString file = first.dir().filePath(textures + QLatin1Char('/') + QString::fromStdString(texture.name));
            if (texture.palette.size() < 768 || texture.pixels.size() < static_cast<size_t>(texture.width) * texture.height ||
                !BMP::writeIndexed8Rgb(file.toStdString(), texture.width, texture.height, texture.palette.data(), texture.pixels.data()))
                VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not write %1").arg(QDir::toNativeSeparators(file)));
        }
        if (!missing.isEmpty())
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("^3Not found, compiled as a grey checker: %1").arg(missing.join(QStringLiteral(", "))));
        std::string error;
        if (!shown->model->WritePreviewQc(qc.toStdString(), target.toStdString(), error, textures.toStdString()))
        {
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: %1").arg(QString::fromStdString(error)));
            return false;
        }
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("QC written: %1").arg(QDir::toNativeSeparators(qc)));
    }
    compileQc(qc);
    return true;
}

void ModelViewerWindow::compileQc(const QString& qc)
{
    const QString studiomdl = SettingsDialog::getStudioMdlPath();
    if (studiomdl.isEmpty() || !QFileInfo(studiomdl).isFile())
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: studiomdl was not found. Set its location in Settings."));
        return;
    }
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Compiling %1 ...").arg(QFileInfo(qc).fileName()));
    m_compiling = true;
    m_compileAgain = false;
    auto result = std::make_shared<QCCompileResult>();
    QThread* worker = QThread::create([result, studiomdl, qc, flags = StudioOptions::compileFlags()]() {
        *result = QCFile::Compile(studiomdl.toStdString(), qc.toStdString(), nullptr, flags);
    });
    connect(worker, &QThread::finished, this, [this, worker, result, qc]() {
        worker->deleteLater();
        m_compiling = false;
        SourceLineDialog::logMessages(*result);
        if (!result->Ok)
        {
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("^1Compile failed: %1").arg(QString::fromStdString(result->Error)));
            if (result->Messages.empty())
            {
                const QStringList lines = QString::fromStdString(result->Output).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                for (const QString& line : lines.mid(std::max<qsizetype>(0, lines.size() - 12))) VortigauntLog::Vortigaunt_Printf(QStringLiteral("^9%1").arg(line.trimmed()));
            }
            emit compiled(false, QString());
        }
        else
        {
            const QString model = QString::fromStdString(result->ModelPath);
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("^2Compiled: %1").arg(QDir::toNativeSeparators(model)));
            // a model already open is read again in its tab, keeping the view
            if (!reload(model)) load(model);
            emit compiled(true, model);
        }
        // a failed compile is watched too, so fixing the file compiles it again
        if (m_watchAction->isChecked())
        {
            watchSources(qc);
            if (m_compileAgain) m_watchTimer->start();
        }
        else
            m_watchedQc = qc;
    });
    worker->start();
}

// the files a QC is made from: what is in its folder and the folders under it that studiomdl reads
static QStringList qcSourceFiles(const QString& qc)
{
    static const QSet<QString> kinds = { QStringLiteral("qc"), QStringLiteral("qci"), QStringLiteral("smd"), QStringLiteral("bmp"), QStringLiteral("png"),
                                         QStringLiteral("tga"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("fbx"), QStringLiteral("glb"),
                                         QStringLiteral("gltf"), QStringLiteral("obj"), QStringLiteral("dff") };
    QStringList files;
    std::function<void(const QDir&, int)> walk = [&](const QDir& folder, int depth) {
        for (const QFileInfo& entry : folder.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot))
        {
            if (files.size() > 4000) return;
            if (entry.isDir())
            {
                // what Vortigaunt makes for a compile is not a source
                if (depth < 3 && entry.fileName() != QLatin1String("vortigaunt_converted")) walk(QDir(entry.absoluteFilePath()), depth + 1);
            }
            else if (kinds.contains(entry.suffix().toLower()) && !entry.fileName().endsWith(QStringLiteral(".vortigaunt.qc"), Qt::CaseInsensitive))
                files << entry.absoluteFilePath();
        }
    };
    walk(QFileInfo(qc).absoluteDir(), 0);
    return files;
}

void ModelViewerWindow::watchSources(const QString& qc)
{
    m_watchedQc = qc;
    const QStringList old = m_watcher->files() + m_watcher->directories();
    if (!old.isEmpty()) m_watcher->removePaths(old);
    const QStringList files = qcSourceFiles(qc);
    QSet<QString> folders;
    for (const QString& file : files) folders.insert(QFileInfo(file).absolutePath());
    if (!files.isEmpty()) m_watcher->addPaths(files);
    if (!folders.isEmpty()) m_watcher->addPaths(QStringList(folders.begin(), folders.end()));
    sourcesChanged();
}

bool ModelViewerWindow::sourcesChanged()
{
    QHash<QString, QPair<qint64, qint64>> stamps;
    for (const QString& file : qcSourceFiles(m_watchedQc))
    {
        const QFileInfo info(file);
        stamps.insert(file, { info.lastModified().toMSecsSinceEpoch(), info.size() });
    }
    const bool changed = stamps != m_watchStamps;
    m_watchStamps = stamps;
    if (changed)
    {
        QStringList lost;
        for (auto it = stamps.begin(); it != stamps.end(); ++it)
            if (!m_watcher->files().contains(it.key())) lost << it.key();
        if (!lost.isEmpty()) m_watcher->addPaths(lost);
    }
    return changed;
}

bool ModelViewerWindow::reload(const QString& path)
{
    const QString whole = QFileInfo(path).absoluteFilePath();
    for (size_t i = 0; i < m_assets.size(); ++i)
    {
        if (m_assets[i].path != whole) continue;
        auto model = std::make_shared<StudioModel>();
        if (!model->Load(whole.toStdString()))
        {
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not read %1: %2").arg(QDir::toNativeSeparators(whole), QString::fromStdString(model->GetError())));
            return true;
        }
        Asset& tab = m_assets[i];
        tab.model = model;
        tab.undo->clear();
        tab.body.assign(model->bodyParts.size(), 0);
        tab.controllers.assign(model->controllers.size(), 0.0f);
        if (tab.sequence >= static_cast<int>(model->sequences.size())) tab.sequence = 0;
        if (tab.skin >= static_cast<int>(model->skinFamilies.size())) tab.skin = 0;
        if (static_cast<int>(i) == m_current) showAsset(static_cast<int>(i));
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("Model read again: %1").arg(QDir::toNativeSeparators(whole)));
        return true;
    }
    return false;
}

QWidget* ModelViewerWindow::buildCameras()
{
    auto* panel = new QWidget();
    auto* layout = new QVBoxLayout(panel);
    auto* top = new QHBoxLayout();
    m_cameraCombo = new QComboBox();
    m_cameraCombo->setObjectName(QStringLiteral("camera"));
    m_cameraCombo->addItems({ tr("Arc Ball"), tr("First Person"), tr("Free Look") });
    top->addWidget(m_cameraCombo);
    auto* previous = new QPushButton(tr("Previous"));
    auto* next = new QPushButton(tr("Next"));
    top->addWidget(previous);
    top->addStretch(1);
    top->addWidget(next);
    top->addStretch(1);
    auto* copy = new QPushButton(tr("Copy"));
    copy->setObjectName(QStringLiteral("copyCamera"));
    copy->setToolTip(tr("Copy this camera, to paste it into another model's viewer"));
    auto* paste = new QPushButton(tr("Paste"));
    paste->setObjectName(QStringLiteral("pasteCamera"));
    paste->setToolTip(tr("Use a copied camera"));
    top->addWidget(copy);
    top->addWidget(paste);
    connect(copy, &QPushButton::clicked, this, &ModelViewerWindow::copyCamera);
    connect(paste, &QPushButton::clicked, this, &ModelViewerWindow::pasteCamera);
    layout->addLayout(top);
    m_cameraStack = new QStackedWidget();
    layout->addWidget(m_cameraStack, 1);

    auto fovRow = [this](QGridLayout* grid, int camera) {
        grid->addWidget(new QLabel(tr("Field Of View")), 0, 0);
        m_fovSpins[camera] = doubleSpin(1.0, 179.0);
        m_fovSpins[camera]->setValue(kDefaultFov[camera]);
        grid->addWidget(m_fovSpins[camera], 0, 1);
        auto* reset = new QPushButton(tr("Default"));
        grid->addWidget(reset, 0, 2);
        connect(reset, &QPushButton::clicked, this, [this, camera]() { m_fovSpins[camera]->setValue(kDefaultFov[camera]); });
        connect(m_fovSpins[camera], QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyCamera);
    };
    auto angleRows = [this](QGridLayout* grid, int which) {
        grid->addWidget(new QLabel(tr("Pitch")), 1, 0);
        m_pitchSpins[which] = doubleSpin(-89.0, 89.0);
        grid->addWidget(m_pitchSpins[which], 1, 1, 1, 2);
        grid->addWidget(new QLabel(tr("Yaw")), 2, 0);
        m_yawSpins[which] = doubleSpin(0.0, 360.0);
        m_yawSpins[which]->setWrapping(true);
        grid->addWidget(m_yawSpins[which], 2, 1, 1, 2);
        for (QDoubleSpinBox* spin : { m_pitchSpins[which], m_yawSpins[which] })
            connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyCameraPlace);
    };

    auto* arc = new QWidget();
    auto* grid = new QGridLayout(arc);
    fovRow(grid, 0);
    angleRows(grid, 0);
    grid->addWidget(new QLabel(tr("Center")), 3, 0);
    m_cameraCenter = vectorEdit(true);
    grid->addWidget(m_cameraCenter.widget, 3, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Distance")), 4, 0);
    m_distanceSpin = doubleSpin(1.0, 100000.0);
    grid->addWidget(m_distanceSpin, 4, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Projection Mode")), 5, 0);
    m_projectionCombo = new QComboBox();
    m_projectionCombo->addItems({ tr("Perspective"), tr("Orthographic") });
    grid->addWidget(m_projectionCombo, 5, 1, 1, 2);
    grid->setRowStretch(6, 1);
    m_cameraStack->addWidget(arc);

    auto* first = new QWidget();
    grid = new QGridLayout(first);
    fovRow(grid, 1);
    grid->setRowStretch(1, 1);
    m_cameraStack->addWidget(first);

    auto* freeLook = new QWidget();
    grid = new QGridLayout(freeLook);
    fovRow(grid, 2);
    angleRows(grid, 1);
    grid->addWidget(new QLabel(tr("Origin")), 3, 0);
    m_freeOrigin = vectorEdit(true);
    grid->addWidget(m_freeOrigin.widget, 3, 1, 1, 2);
    grid->setRowStretch(4, 1);
    m_cameraStack->addWidget(freeLook);

    for (const VectorEdit* edit : { &m_cameraCenter, &m_freeOrigin })
        for (QDoubleSpinBox* spin : edit->axis) connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyCameraPlace);
    connect(m_distanceSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyCameraPlace);
    connect(m_projectionCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::applyCamera);
    connect(m_cameraCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::applyCamera);
    connect(previous, &QPushButton::clicked, this, [this]() { m_cameraCombo->setCurrentIndex((m_cameraCombo->currentIndex() + 2) % 3); });
    connect(next, &QPushButton::clicked, this, [this]() { m_cameraCombo->setCurrentIndex((m_cameraCombo->currentIndex() + 1) % 3); });
    return panel;
}

QWidget* ModelViewerWindow::buildScene()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* objects = new QListWidget();
    objects->addItems({ tr("Model"), tr("Ground"), tr("Background") });
    objects->setMaximumWidth(160);
    row->addWidget(objects);
    auto* stack = new QStackedWidget();
    row->addWidget(stack, 1);

    auto* model = new QWidget();
    auto* layout = new QVBoxLayout(model);
    auto* origin = new QHBoxLayout();
    origin->addWidget(new QLabel(tr("Origin")));
    m_origin = vectorEdit(true);
    origin->addWidget(m_origin.widget, 1);
    layout->addLayout(origin);
    auto* toOrigin = new QPushButton(tr("Center On World Origin"));
    auto* toGround = new QPushButton(tr("Align On Ground"));
    layout->addWidget(toOrigin);
    layout->addWidget(toGround);
    layout->addStretch(1);
    stack->addWidget(model);

    const StudioModelView::Scene start;
    auto* ground = new QWidget();
    auto* grid = new QGridLayout(ground);
    m_groundPath = new QLineEdit();
    m_groundPath->setObjectName(QStringLiteral("groundTexture"));
    auto* browseGround = new QPushButton(QStringLiteral("..."));
    grid->addWidget(m_groundPath, 0, 0, 1, 2);
    grid->addWidget(browseGround, 0, 2);
    m_showGround = new QCheckBox(tr("Show Ground"));
    grid->addWidget(m_showGround, 1, 0);
    m_groundTextured = new QCheckBox(tr("Enable Texture"));
    grid->addWidget(m_groundTextured, 1, 1, 1, 2);
    m_mirrorGround = new QCheckBox(tr("Mirror Model"));
    grid->addWidget(m_mirrorGround, 2, 0);
    m_tiling = new QGroupBox(tr("Enable Tiling"));
    m_tiling->setCheckable(true);
    m_tiling->setChecked(start.tiling);
    auto* tilingRow = new QHBoxLayout(m_tiling);
    tilingRow->addWidget(new QLabel(tr("Tile Size")));
    m_tileSize = new QSpinBox();
    m_tileSize->setRange(1, 1024);
    m_tileSize->setValue(start.tileSize);
    tilingRow->addWidget(m_tileSize);
    grid->addWidget(m_tiling, 2, 1, 1, 2);
    auto* groundOrigin = new QHBoxLayout();
    groundOrigin->addWidget(new QLabel(tr("Origin")));
    m_groundOrigin = vectorEdit(true);
    groundOrigin->addWidget(m_groundOrigin.widget, 1);
    grid->addLayout(groundOrigin, 3, 0, 1, 3);
    grid->addWidget(new QLabel(tr("Ground Length")), 4, 0);
    m_groundLength = doubleSpin(16.0, 16384.0, 0);
    m_groundLength->setValue(start.groundLength);
    grid->addWidget(m_groundLength, 4, 1, 1, 2);
    grid->setRowStretch(5, 1);
    stack->addWidget(ground);

    auto* background = new QWidget();
    grid = new QGridLayout(background);
    m_backgroundPath = new QLineEdit();
    m_backgroundPath->setObjectName(QStringLiteral("backgroundTexture"));
    auto* browseBackground = new QPushButton(QStringLiteral("..."));
    grid->addWidget(m_backgroundPath, 0, 0);
    grid->addWidget(browseBackground, 0, 1);
    m_showBackground = new QCheckBox(tr("Show Background"));
    grid->addWidget(m_showBackground, 1, 0, 1, 2);
    auto* colour = new QPushButton(tr("Background colour..."));
    grid->addWidget(colour, 2, 0, 1, 2, Qt::AlignLeft);
    grid->setRowStretch(3, 1);
    stack->addWidget(background);

    connect(objects, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    objects->setCurrentRow(0);
    for (QDoubleSpinBox* spin : m_origin.axis) connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyPlacement);
    connect(toOrigin, &QPushButton::clicked, this, [this]() {
        m_origin.set(aiVector3D());
        applyPlacement();
    });
    connect(toGround, &QPushButton::clicked, this, [this]() {
        QVector3D low, high;
        if (!m_view->bounds(low, high, 0)) return;
        aiVector3D place = m_origin.value();
        place.z -= low.z() - m_groundOrigin.value().z;
        m_origin.set(place);
        applyPlacement();
    });
    connect(m_showGround, &QCheckBox::toggled, this, &ModelViewerWindow::applyDisplay);
    // choosing an image enables it
    auto browse = [this](QLineEdit* path, QCheckBox* use) {
        const QString picked = QFileDialog::getOpenFileName(this, tr("Open an image"), path->text(), tr("Images (*.png *.bmp *.jpg *.tga)"));
        if (picked.isEmpty()) return;
        path->setText(picked);
        use->setChecked(true);
        applyScene();
    };
    connect(browseGround, &QPushButton::clicked, this, [browse, this]() { browse(m_groundPath, m_groundTextured); });
    connect(browseBackground, &QPushButton::clicked, this, [browse, this]() { browse(m_backgroundPath, m_showBackground); });
    for (QLineEdit* path : { m_groundPath, m_backgroundPath }) connect(path, &QLineEdit::editingFinished, this, &ModelViewerWindow::applyScene);
    for (QCheckBox* box : { m_groundTextured, m_mirrorGround, m_showBackground }) connect(box, &QCheckBox::toggled, this, &ModelViewerWindow::applyScene);
    connect(m_tiling, &QGroupBox::toggled, this, &ModelViewerWindow::applyScene);
    connect(m_tileSize, QOverload<int>::of(&QSpinBox::valueChanged), this, &ModelViewerWindow::applyScene);
    connect(m_groundLength, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyScene);
    for (QDoubleSpinBox* spin : m_groundOrigin.axis) connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &ModelViewerWindow::applyScene);
    connect(colour, &QPushButton::clicked, this, [this]() {
        const QColor picked = QColorDialog::getColor(Qt::black, this, tr("Background colour"));
        if (picked.isValid()) m_view->setBackground(picked);
    });
    return panel;
}

void ModelViewerWindow::applyScene()
{
    StudioModelView::Scene scene = m_view->scene();
    // reload the image only when the file changes
    auto picture = [](QLineEdit* path, QImage& image) {
        const QString file = path->text();
        if (path->property("loaded").toString() == file) return;
        path->setProperty("loaded", file);
        image = file.isEmpty() ? QImage() : QImage(file);
        if (!file.isEmpty() && image.isNull())
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not read the image %1").arg(QDir::toNativeSeparators(file)));
    };
    picture(m_groundPath, scene.groundTexture);
    picture(m_backgroundPath, scene.background);
    scene.groundTextured = m_groundTextured->isChecked();
    scene.mirror = m_mirrorGround->isChecked();
    scene.tiling = m_tiling->isChecked();
    scene.tileSize = m_tileSize->value();
    scene.groundLength = static_cast<float>(m_groundLength->value());
    const aiVector3D middle = m_groundOrigin.value();
    scene.groundOrigin = QVector3D(middle.x, middle.y, middle.z);
    scene.showBackground = m_showBackground->isChecked();
    m_view->setScene(scene);
}

QWidget* ModelViewerWindow::buildDisplay()
{
    using Display = StudioModelView::Display;
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Render Mode")), 0, 0, 1, 2);
    m_modeCombo = new QComboBox();
    m_modeCombo->setObjectName(QStringLiteral("mode"));
    m_modeCombo->addItems({ tr("Wireframe"), tr("Flat Shaded"), tr("Smooth Shaded"), tr("Texture Shaded") });
    m_modeCombo->setCurrentIndex(3);
    grid->addWidget(m_modeCombo, 1, 0, 1, 2);
    grid->addWidget(new QLabel(tr("Opacity")), 2, 0);
    m_opacityLabel = new QLabel(QStringLiteral("100%"));
    grid->addWidget(m_opacityLabel, 2, 1, Qt::AlignRight);
    m_opacitySlider = new QSlider(Qt::Horizontal);
    m_opacitySlider->setRange(0, 100);
    m_opacitySlider->setValue(100);
    grid->addWidget(m_opacitySlider, 3, 0, 1, 2);
    row->addLayout(grid);
    row->addSpacing(12);

    const Display start;
    auto check = [this, &start](QVBoxLayout* column, const QString& text, bool Display::*member) {
        auto* box = new QCheckBox(text);
        column->addWidget(box);
        if (member)
        {
            box->setChecked(start.*member);
            m_displayChecks.emplace_back(box, member);
            connect(box, &QCheckBox::toggled, this, &ModelViewerWindow::applyDisplay);
        }
        else
            unavailable(box);
        return box;
    };
    auto* first = new QVBoxLayout();
    grid->addLayout(first, 4, 0, 1, 2);
    check(first, tr("Backface Culling"), &Display::backfaceCulling);
    check(first, tr("Wireframe Overlay"), &Display::wireframeOverlay);
    check(first, tr("Draw Shadows"), &Display::shadows);
    check(first, tr("Fix Shadow Z Fighting"), &Display::fixShadowZFighting);
    grid->setRowStretch(5, 1);

    auto* second = new QVBoxLayout();
    check(second, tr("Show Hitboxes"), &Display::hitboxes);
    check(second, tr("Show Bones"), &Display::bones);
    check(second, tr("Show Attachments"), &Display::attachments);
    check(second, tr("Show Eye Position"), &Display::eyePosition);
    check(second, tr("Show Bounding Box"), &Display::boundingBox);
    check(second, tr("Show Clipping Box"), &Display::clippingBox);
    check(second, tr("Show Animated Bounds"), &Display::animatedBounds)
        ->setToolTip(tr("The box every vertex stays in, over every frame of every sequence"));
    check(second, tr("Show Muzzle Flashes"), &Display::muzzleFlashes)
        ->setToolTip(tr("Muzzle flash events (5001, 5011, 5021, 5031) show the game's muzzle flash sprite at their attachment"));
    check(second, tr("Show Shell Ejection"), &Display::shells)
        ->setToolTip(tr("As a view model fires, a shell is thrown from its second attachment"));
    check(second, tr("Show Normals"), &Display::normals);
    second->addStretch(1);
    row->addLayout(second);

    auto* third = new QVBoxLayout();
    check(third, tr("Show Axes"), &Display::axes);
    check(third, tr("Show Player Hitbox"), &Display::playerBox);
    check(third, tr("Mirror On X Axis"), &Display::mirrorX);
    check(third, tr("Mirror On Y Axis"), &Display::mirrorY);
    check(third, tr("Mirror On Z Axis"), &Display::mirrorZ);
    third->addStretch(1);
    row->addLayout(third);

    auto* fourth = new QVBoxLayout();
    check(fourth, tr("Show Crosshair"), &Display::crosshair);
    check(fourth, tr("Show Guidelines"), &Display::guidelines);
    check(fourth, tr("Show Off-screen Areas"), &Display::offscreenAreas);
    auto* aspect = new QGroupBox(tr("Aspect Ratio"));
    auto* aspectRow = new QHBoxLayout(aspect);
    m_aspectWidth = new QSpinBox();
    m_aspectHeight = new QSpinBox();
    for (QSpinBox* side : { m_aspectWidth, m_aspectHeight })
    {
        side->setRange(1, 100);
        connect(side, QOverload<int>::of(&QSpinBox::valueChanged), this, &ModelViewerWindow::applyDisplay);
    }
    m_aspectWidth->setValue(start.aspectWidth);
    m_aspectHeight->setValue(start.aspectHeight);
    aspectRow->addWidget(m_aspectWidth);
    aspectRow->addWidget(new QLabel(QStringLiteral("/")));
    aspectRow->addWidget(m_aspectHeight);
    fourth->addWidget(aspect);
    fourth->addStretch(1);
    row->addLayout(fourth);

    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::applyDisplay);
    connect(m_opacitySlider, &QSlider::valueChanged, this, [this](int percent) {
        m_opacityLabel->setText(QStringLiteral("%1%").arg(percent));
        applyDisplay();
    });
    return panel;
}

QWidget* ModelViewerWindow::buildSequences()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    m_sequenceCombo = new QComboBox();
    m_sequenceCombo->setObjectName(QStringLiteral("sequences"));
    grid->addWidget(m_sequenceCombo, 0, 0, 1, 2);
    grid->addWidget(new QLabel(tr("Looping Mode")), 1, 0);
    m_loopCombo = new QComboBox();
    m_loopCombo->addItems({ tr("Always Loop"), tr("Never Loop"), tr("Default") });
    m_loopCombo->setCurrentIndex(2);
    m_loopCombo->setToolTip(tr("Controls the viewer's looping mode. Default uses the sequence setting."));
    grid->addWidget(m_loopCombo, 1, 1);
    grid->addWidget(new QLabel(tr("Blends")), 2, 0);
    m_blendCount = number();
    grid->addWidget(m_blendCount, 2, 1);
    grid->addWidget(new QLabel(tr("Duration")), 3, 0);
    m_duration = number();
    grid->addWidget(m_duration, 3, 1);
    grid->addWidget(new QLabel(tr("Frames")), 4, 0);
    m_frameCount = number();
    grid->addWidget(m_frameCount, 4, 1);
    auto* blends = new QGroupBox(tr("Blends"));
    auto* blendGrid = new QGridLayout(blends);
    auto* blendMode = new QComboBox();
    blendMode->addItems({ tr("Standard"), tr("Counter-Strike") });
    unavailable(blendMode);
    blendGrid->addWidget(blendMode, 0, 0, 1, 3);
    blendGrid->addWidget(new QLabel(QStringLiteral("X")), 1, 0);
    m_blendSlider = new QSlider(Qt::Horizontal);
    m_blendSlider->setRange(0, kBlendSteps);
    m_blendSlider->setValue(kBlendSteps / 2);
    blendGrid->addWidget(m_blendSlider, 1, 1);
    m_blendSpin = doubleSpin(-360.0, 360.0);
    blendGrid->addWidget(m_blendSpin, 1, 2);
    blendGrid->addWidget(new QLabel(QStringLiteral("Y")), 2, 0);
    auto* blendY = new QSlider(Qt::Horizontal);
    auto* blendYSpin = doubleSpin(-360.0, 360.0);
    blendGrid->addWidget(blendY, 2, 1);
    blendGrid->addWidget(blendYSpin, 2, 2);
    unavailable(blendY);
    unavailable(blendYSpin);
    grid->addWidget(blends, 5, 0, 1, 2);
    grid->setRowStretch(6, 1);
    row->addLayout(grid, 1);

    auto* properties = new QGroupBox(tr("Properties"));
    grid = new QGridLayout(properties);
    grid->addWidget(new QLabel(tr("Name")), 0, 0);
    m_sequenceName = new QLineEdit();
    m_sequenceName->setObjectName(QStringLiteral("sequenceName"));
    m_sequenceName->setMaxLength(31);
    m_sequenceName->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[!-~]*")), m_sequenceName));
    grid->addWidget(m_sequenceName, 0, 1);
    m_isLooping = new QCheckBox(tr("Is Looping"));
    grid->addWidget(m_isLooping, 1, 0, 1, 2);
    grid->addWidget(new QLabel(tr("FPS")), 2, 0);
    m_sequenceFps = doubleSpin(0.0, 1000.0);
    m_sequenceFps->setObjectName(QStringLiteral("sequenceFps"));
    grid->addWidget(m_sequenceFps, 2, 1);
    grid->addWidget(new QLabel(tr("Activity")), 3, 0);
    m_activity = new QSpinBox();
    m_activity->setRange(0, 100000);
    m_activity->setSpecialValueText(tr("None (0)"));
    grid->addWidget(m_activity, 3, 1);
    grid->addWidget(new QLabel(tr("Activity Weight")), 4, 0);
    m_activityWeight = new QSpinBox();
    m_activityWeight->setRange(-100000, 100000);
    grid->addWidget(m_activityWeight, 4, 1);
    grid->addWidget(new QLabel(tr("Linear Movement")), 5, 0);
    m_linearMovement = vectorEdit(true);
    grid->addWidget(m_linearMovement.widget, 5, 1);
    grid->setRowStretch(6, 1);
    row->addWidget(properties, 1);

    auto* events = new QGroupBox(tr("Events"));
    grid = new QGridLayout(events);
    m_eventCombo = new QComboBox();
    grid->addWidget(m_eventCombo, 0, 0);
    auto* add = new QPushButton(QStringLiteral("+"));
    add->setObjectName(QStringLiteral("addEvent"));
    add->setToolTip(tr("Add New Event"));
    auto* remove = new QPushButton(QStringLiteral("-"));
    remove->setObjectName(QStringLiteral("removeEvent"));
    remove->setToolTip(tr("Remove Current Event"));
    for (QPushButton* button : { add, remove }) button->setMaximumWidth(30);
    grid->addWidget(add, 0, 1);
    grid->addWidget(remove, 0, 2);
    auto* data = new QGridLayout();
    data->addWidget(new QLabel(tr("Frame")), 0, 0);
    m_eventFrame = new QSpinBox();
    m_eventFrame->setRange(0, 100000);
    data->addWidget(m_eventFrame, 0, 1);
    data->addWidget(new QLabel(tr("Id")), 1, 0);
    m_eventId = new QSpinBox();
    m_eventId->setRange(-1000000, 1000000);
    data->addWidget(m_eventId, 1, 1);
    data->addWidget(new QLabel(tr("Options")), 2, 0);
    m_eventOptions = new QLineEdit();
    m_eventOptions->setMaxLength(63);
    data->addWidget(m_eventOptions, 2, 1);
    data->setRowStretch(3, 1);
    grid->addLayout(data, 1, 0, 1, 3);
    grid->setRowStretch(1, 1);
    row->addWidget(events, 1);

    connect(add, &QPushButton::clicked, this, [this]() {
        const int sequence = m_sequenceCombo->currentIndex();
        editModel(tr("Add New Event"), QString(), [sequence](StudioModel& model) {
            if (sequence >= 0 && sequence < static_cast<int>(model.sequences.size())) model.sequences[sequence].events.push_back({});
        });
        m_eventCombo->setCurrentIndex(m_eventCombo->count() - 1);
    });
    connect(remove, &QPushButton::clicked, this, [this]() {
        const int sequence = m_sequenceCombo->currentIndex(), event = m_eventCombo->currentIndex();
        editModel(tr("Remove Current Event"), QString(), [sequence, event](StudioModel& model) {
            if (sequence < 0 || sequence >= static_cast<int>(model.sequences.size())) return;
            std::vector<StudioEvent>& events = model.sequences[sequence].events;
            if (event >= 0 && event < static_cast<int>(events.size())) events.erase(events.begin() + event);
        });
    });
    connect(m_sequenceCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showSequence);
    connect(m_eventCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showSequenceEvent);
    connect(m_loopCombo, &QComboBox::currentIndexChanged, this, [this](int mode) {
        const int looping[] = { StudioModelView::AlwaysLoop, StudioModelView::NeverLoop, StudioModelView::SequenceLooping };
        m_view->setLooping(looping[std::clamp(mode, 0, 2)]);
    });
    auto aim = [this]() {
        const Asset* shown = asset();
        if (!shown || shown->sequence < 0 || shown->sequence >= static_cast<int>(shown->model->sequences.size())) return;
        const StudioSequence& sequence = shown->model->sequences[shown->sequence];
        const float place = m_blendSlider->value() / static_cast<float>(kBlendSteps);
        const float degrees = sequence.blendStart + (sequence.blendEnd - sequence.blendStart) * place;
        const QSignalBlocker block(m_blendSpin);
        m_blendSpin->setValue(degrees);
        m_view->setAimPitch(0, degrees);
    };
    connect(m_blendSlider, &QSlider::valueChanged, this, aim);
    connect(m_blendSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double degrees) {
        const Asset* shown = asset();
        if (!shown || shown->sequence < 0 || shown->sequence >= static_cast<int>(shown->model->sequences.size())) return;
        const StudioSequence& sequence = shown->model->sequences[shown->sequence];
        const float reach = sequence.blendEnd - sequence.blendStart;
        const QSignalBlocker block(m_blendSlider);
        if (reach != 0.0f) m_blendSlider->setValue(static_cast<int>(std::lround((degrees - sequence.blendStart) / reach * kBlendSteps)));
        m_view->setAimPitch(0, static_cast<float>(degrees));
    });
    return panel;
}

QWidget* ModelViewerWindow::buildBody()
{
    auto* panel = new QWidget();
    auto* grid = new QGridLayout(panel);
    auto label = [grid](const QString& text, int row) { grid->addWidget(new QLabel(text), row, 0); };
    label(tr("Part"), 0);
    m_partCombo = new QComboBox();
    grid->addWidget(m_partCombo, 0, 1);
    label(tr("Submodel"), 1);
    m_subModelCombo = new QComboBox();
    grid->addWidget(m_subModelCombo, 1, 1);
    label(tr("Skin"), 2);
    m_skinCombo = new QComboBox();
    m_skinCombo->setObjectName(QStringLiteral("skin"));
    grid->addWidget(m_skinCombo, 2, 1);
    label(tr("Name"), 3);
    m_subModelName = new QLineEdit();
    m_subModelName->setMaxLength(63);
    grid->addWidget(m_subModelName, 3, 1);
    label(tr("# Meshes"), 4);
    m_meshCount = number();
    grid->addWidget(m_meshCount, 4, 1);
    label(tr("# Vertices"), 5);
    m_vertexCount = number();
    grid->addWidget(m_vertexCount, 5, 1);
    label(tr("# Normals"), 6);
    m_normalCount = number();
    grid->addWidget(m_normalCount, 6, 1);
    label(tr("Body Value"), 7);
    m_bodyValue = new QLineEdit();
    m_bodyValue->setReadOnly(true);
    m_bodyValue->setAlignment(Qt::AlignRight);
    grid->addWidget(m_bodyValue, 7, 1);
    grid->setRowStretch(8, 1);
    grid->setColumnStretch(1, 1);

    connect(m_partCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showPart);
    connect(m_subModelCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showSubModel);
    connect(m_skinCombo, &QComboBox::currentIndexChanged, this, [this](int skin) {
        if (Asset* shown = asset(); shown && skin >= 0)
        {
            shown->skin = skin;
            m_view->setSkin(0, skin);
        }
    });
    return panel;
}

QWidget* ModelViewerWindow::buildTextures()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    m_textureCombo = new QComboBox();
    m_textureCombo->setObjectName(QStringLiteral("textures"));
    grid->addWidget(m_textureCombo, 0, 0, 1, 3);
    grid->addWidget(new QLabel(tr("Name")), 1, 0);
    m_textureName = new QLineEdit();
    m_textureName->setMaxLength(63);
    grid->addWidget(m_textureName, 1, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Texture Scale")), 2, 0);
    m_scaleSlider = new QSlider(Qt::Horizontal);
    m_scaleSlider->setRange(1, 20);
    grid->addWidget(m_scaleSlider, 2, 1);
    m_scaleSpin = doubleSpin(1.0, 20.0);
    grid->addWidget(m_scaleSpin, 2, 2);
    auto* mesh = new QGroupBox(tr("Mesh"));
    auto* meshGrid = new QGridLayout(mesh);
    m_meshCombo = new QComboBox();
    meshGrid->addWidget(m_meshCombo, 0, 0, Qt::AlignTop);
    auto* uvColumn = new QVBoxLayout();
    m_showUv = new QCheckBox(tr("Show UV Map"));
    m_overlayUv = new QCheckBox(tr("Overlay UV Map"));
    m_smoothUv = new QCheckBox(tr("Anti-Alias Lines"));
    for (QCheckBox* box : { m_showUv, m_overlayUv, m_smoothUv }) uvColumn->addWidget(box);
    meshGrid->addLayout(uvColumn, 0, 1);
    meshGrid->setRowStretch(1, 1);
    grid->addWidget(mesh, 3, 0, 1, 3);
    grid->setRowStretch(4, 1);
    row->addLayout(grid, 2);

    grid = new QGridLayout();
    auto* flags = new QGroupBox(tr("Flags"));
    auto* flagColumn = new QVBoxLayout(flags);
    const std::pair<QString, int> flagNames[] = { { tr("Chrome"), STUDIO_NF_CHROME },       { tr("Additive"), STUDIO_NF_ADDITIVE },
                                                  { tr("Transparent"), STUDIO_NF_MASKED },  { tr("Flat Shade"), STUDIO_NF_FLATSHADE },
                                                  { tr("Fullbright"), STUDIO_NF_FULLBRIGHT }, { tr("Mipmaps"), STUDIO_NF_MIPMAPS } };
    for (const auto& [text, flag] : flagNames)
    {
        auto* box = new QCheckBox(text);
        flagColumn->addWidget(box);
        m_textureFlags.emplace_back(box, flag);
    }
    flagColumn->addStretch(1);
    grid->addWidget(flags, 1, 0, 6, 2);
    auto* importOne = new QPushButton(tr("Import Texture"));
    auto* exportOne = new QPushButton(tr("Export Texture"));
    auto* exportUv = new QPushButton(tr("Export UV Map"));
    auto* importAll = new QPushButton(tr("Import All Textures"));
    auto* exportAll = new QPushButton(tr("Export All Textures"));
    int place = 1;
    for (QPushButton* button : { importOne, exportOne, exportUv, importAll, exportAll }) grid->addWidget(button, place++, 2);
    connect(importOne, &QPushButton::clicked, this, &ModelViewerWindow::importTexture);
    connect(importAll, &QPushButton::clicked, this, &ModelViewerWindow::importAllTextures);
    grid->setRowStretch(6, 1);
    row->addLayout(grid, 1);

    grid = new QGridLayout();
    auto colour = [this, grid](const QString& text, int line, QSlider*& slider, QSpinBox*& spin) {
        grid->addWidget(new QLabel(text), line, 0);
        slider = new QSlider(Qt::Horizontal);
        spin = new QSpinBox();
        // palette on the far left
        slider->setRange(-1, 255);
        spin->setRange(-1, 255);
        spin->setSpecialValueText(tr("Off"));
        slider->setValue(-1);
        spin->setValue(-1);
        grid->addWidget(slider, line, 1);
        grid->addWidget(spin, line, 2);
        connect(slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), slider, &QSlider::setValue);
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() {
            const int top = m_topSpin->value(), bottom = m_bottomSpin->value();
            m_colormapValue->setText(QString::number(top < 0 || bottom < 0 ? 0 : top | (bottom << 8)));
            m_view->setColormap(0, top, bottom);
            showTexture();
        });
    };
    m_colormapValue = new QLineEdit(QStringLiteral("0"));
    m_colormapValue->setReadOnly(true);
    colour(tr("Top Color"), 0, m_topSlider, m_topSpin);
    colour(tr("Bottom Color"), 1, m_bottomSlider, m_bottomSpin);
    grid->addWidget(new QLabel(tr("Colormap value")), 2, 0);
    grid->addWidget(m_colormapValue, 2, 1, 1, 2);
    grid->setRowStretch(3, 1);
    row->addLayout(grid, 2);

    connect(m_textureCombo, &QComboBox::currentIndexChanged, this, [this](int texture) {
        const QSignalBlocker block(m_meshCombo);
        m_meshCombo->clear();
        const Asset* shown = asset();
        if (shown && texture >= 0)
        {
            m_meshCombo->addItem(tr("All"));
            int count = 0;
            for (const StudioBodyPart& part : shown->model->bodyParts)
                for (const StudioSubModel& sub : part.models)
                    for (const StudioMesh& each : sub.meshes)
                        if (each.texture == texture) m_meshCombo->addItem(tr("Mesh %1").arg(++count));
        }
        showTexture();
    });
    connect(m_meshCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showTexture);
    connect(m_scaleSlider, &QSlider::valueChanged, m_scaleSpin, [this](int scale) { m_scaleSpin->setValue(scale); });
    connect(m_scaleSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double scale) {
        const QSignalBlocker block(m_scaleSlider);
        m_scaleSlider->setValue(static_cast<int>(scale));
        showTexture();
    });
    for (QCheckBox* box : { m_showUv, m_overlayUv, m_smoothUv }) connect(box, &QCheckBox::toggled, this, &ModelViewerWindow::showTexture);
    connect(exportOne, &QPushButton::clicked, this, &ModelViewerWindow::exportTexture);
    connect(exportUv, &QPushButton::clicked, this, &ModelViewerWindow::exportUvMap);
    connect(exportAll, &QPushButton::clicked, this, &ModelViewerWindow::exportAllTextures);
    return panel;
}

QWidget* ModelViewerWindow::buildUvMap()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Texture")), 0, 0);
    m_uvTexture = new QComboBox();
    m_uvTexture->setObjectName(QStringLiteral("uvTexture"));
    grid->addWidget(m_uvTexture, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Mesh")), 1, 0);
    m_uvMesh = new QComboBox();
    m_uvMesh->setObjectName(QStringLiteral("uvMesh"));
    grid->addWidget(m_uvMesh, 1, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Select")), 2, 0);
    auto* islands = new QRadioButton(tr("Islands"));
    islands->setToolTip(tr("A click takes every face joined to the one clicked"));
    islands->setChecked(true);
    auto* points = new QRadioButton(tr("Points"));
    points->setObjectName(QStringLiteral("uvPoints"));
    grid->addWidget(islands, 2, 1);
    grid->addWidget(points, 2, 2);
    m_uvPicture = new QCheckBox(tr("Show Texture"));
    m_uvPicture->setChecked(true);
    grid->addWidget(m_uvPicture, 3, 0, 1, 3);
    m_uvSelection = new QLabel();
    grid->addWidget(m_uvSelection, 4, 0, 1, 3);
    auto* help = new QLabel(tr("Drag a face or point to move it, drag on empty space to box-select (Shift adds, Ctrl removes). "
                               "Right or middle drag pans, the wheel zooms, F frames the texture."));
    help->setWordWrap(true);
    help->setMaximumWidth(260);
    grid->addWidget(help, 5, 0, 1, 3);
    grid->setRowStretch(6, 1);
    row->addLayout(grid);

    // edits act on the selection, or on everything when nothing is selected
    grid = new QGridLayout();
    auto* moveBox = new QGroupBox(tr("Move (pixels)"));
    auto* moveGrid = new QGridLayout(moveBox);
    m_uvMoveU = doubleSpin(-4096.0, 4096.0, 1);
    m_uvMoveV = doubleSpin(-4096.0, 4096.0, 1);
    moveGrid->addWidget(new QLabel(QStringLiteral("U")), 0, 0);
    moveGrid->addWidget(m_uvMoveU, 0, 1);
    moveGrid->addWidget(new QLabel(QStringLiteral("V")), 0, 2);
    moveGrid->addWidget(m_uvMoveV, 0, 3);
    auto* move = new QPushButton(tr("Move"));
    moveGrid->addWidget(move, 0, 4);
    grid->addWidget(moveBox, 0, 0);
    auto* rotateBox = new QGroupBox(tr("Rotate"));
    auto* rotateGrid = new QGridLayout(rotateBox);
    m_uvAngle = doubleSpin(-360.0, 360.0, 1);
    m_uvAngle->setValue(90.0);
    m_uvAngle->setSuffix(QStringLiteral("°"));
    rotateGrid->addWidget(m_uvAngle, 0, 0);
    auto* rotate = new QPushButton(tr("Rotate"));
    rotateGrid->addWidget(rotate, 0, 1);
    grid->addWidget(rotateBox, 1, 0);
    auto* scaleBox = new QGroupBox(tr("Scale (%)"));
    auto* scaleGrid = new QGridLayout(scaleBox);
    m_uvScaleU = doubleSpin(-1000.0, 1000.0, 1);
    m_uvScaleV = doubleSpin(-1000.0, 1000.0, 1);
    m_uvScaleU->setValue(100.0);
    m_uvScaleV->setValue(100.0);
    scaleGrid->addWidget(new QLabel(QStringLiteral("U")), 0, 0);
    scaleGrid->addWidget(m_uvScaleU, 0, 1);
    scaleGrid->addWidget(new QLabel(QStringLiteral("V")), 0, 2);
    scaleGrid->addWidget(m_uvScaleV, 0, 3);
    auto* scale = new QPushButton(tr("Scale"));
    scaleGrid->addWidget(scale, 0, 4);
    grid->addWidget(scaleBox, 2, 0);
    grid->setRowStretch(3, 1);
    row->addLayout(grid);

    auto* column = new QVBoxLayout();
    auto* flipU = new QPushButton(tr("Flip Horizontally"));
    auto* flipV = new QPushButton(tr("Flip Vertically"));
    auto* fit = new QPushButton(tr("Fit to Texture"));
    fit->setToolTip(tr("Stretches the selection over the whole texture"));
    auto* snap = new QPushButton(tr("Snap to Pixels"));
    snap->setToolTip(tr("Rounds to whole pixels, as the model file keeps them"));
    auto* all = new QPushButton(tr("Select All"));
    auto* none = new QPushButton(tr("Select None"));
    auto* frame = new QPushButton(tr("Fit View"));
    for (QPushButton* button : { flipU, flipV, fit, snap, all, none, frame }) column->addWidget(button);
    column->addStretch(1);
    row->addLayout(column);

    connect(m_uvTexture, &QComboBox::currentIndexChanged, this, [this](int texture) {
        const QSignalBlocker block(m_uvMesh);
        m_uvMesh->clear();
        const Asset* shown = asset();
        if (shown && texture >= 0)
        {
            m_uvMesh->addItem(tr("All"));
            int count = 0;
            for (const StudioBodyPart& part : shown->model->bodyParts)
                for (const StudioSubModel& sub : part.models)
                    for (const StudioMesh& each : sub.meshes)
                        if (each.texture == texture) m_uvMesh->addItem(tr("Mesh %1").arg(++count));
        }
        showUvMap();
    });
    connect(m_uvMesh, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showUvMap);
    connect(m_uvPicture, &QCheckBox::toggled, this, &ModelViewerWindow::showUvMap);
    connect(points, &QRadioButton::toggled, this, [this](bool on) { m_uvEditor->setSelectMode(on ? UvMapEditor::SelectPoints : UvMapEditor::SelectIslands); });
    connect(m_uvEditor, &UvMapEditor::selectionChanged, this, [this](int count) {
        m_uvSelection->setText(count ? tr("Selected points: %1").arg(count) : tr("Nothing selected: edits move everything"));
    });
    // a drag is one undo step
    connect(m_uvEditor, &UvMapEditor::edited, this, [this](bool finished) {
        editModel(tr("Edit UV Map"), QStringLiteral("uv %1").arg(m_uvStep), [this](StudioModel& model) { m_uvEditor->apply(model); });
        if (finished) ++m_uvStep;
    });
    connect(move, &QPushButton::clicked, this, [this]() { m_uvEditor->move(QPointF(m_uvMoveU->value(), m_uvMoveV->value())); });
    connect(rotate, &QPushButton::clicked, this, [this]() { m_uvEditor->rotate(m_uvAngle->value()); });
    connect(scale, &QPushButton::clicked, this, [this]() { m_uvEditor->scale(m_uvScaleU->value() / 100.0, m_uvScaleV->value() / 100.0); });
    connect(flipU, &QPushButton::clicked, this, [this]() { m_uvEditor->flip(true); });
    connect(flipV, &QPushButton::clicked, this, [this]() { m_uvEditor->flip(false); });
    connect(fit, &QPushButton::clicked, m_uvEditor, &UvMapEditor::fitToTexture);
    connect(snap, &QPushButton::clicked, m_uvEditor, &UvMapEditor::snapToPixels);
    connect(all, &QPushButton::clicked, m_uvEditor, &UvMapEditor::selectAll);
    connect(none, &QPushButton::clicked, m_uvEditor, &UvMapEditor::selectNone);
    connect(frame, &QPushButton::clicked, m_uvEditor, &UvMapEditor::frame);
    m_uvSelection->setText(tr("Nothing selected: edits move everything"));
    return panel;
}

void ModelViewerWindow::showUvMap()
{
    // only while the panel is open
    if (m_uvEditor->isHidden()) return;
    const Asset* shown = asset();
    if (!shown) return;
    const int texture = m_uvTexture->currentIndex();
    m_uvEditor->setMeshes(*shown->model, texture, m_uvMesh->currentIndex() - 1);
    const bool known = texture >= 0 && texture < static_cast<int>(shown->model->textures.size());
    m_uvEditor->setPicture(known && m_uvPicture->isChecked()
                               ? StudioModelView::textureImage(shown->model->textures[texture], m_topSpin->value(), m_bottomSpin->value())
                               : QImage());
}

QWidget* ModelViewerWindow::buildReduce()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Body Part")), 0, 0);
    m_reducePart = new QComboBox();
    m_reducePart->setObjectName(QStringLiteral("reducePart"));
    grid->addWidget(m_reducePart, 0, 1);
    grid->addWidget(new QLabel(tr("Submodel")), 1, 0);
    m_reduceSubModel = new QComboBox();
    m_reduceSubModel->setObjectName(QStringLiteral("reduceSubModel"));
    grid->addWidget(m_reduceSubModel, 1, 1);
    grid->addWidget(new QLabel(tr("Texture")), 2, 0);
    m_reduceTexture = new QComboBox();
    m_reduceTexture->setObjectName(QStringLiteral("reduceTexture"));
    grid->addWidget(m_reduceTexture, 2, 1);
    m_reduceCount = new QLabel();
    m_reduceCount->setObjectName(QStringLiteral("reduceCount"));
    grid->addWidget(m_reduceCount, 3, 0, 1, 2);
    grid->setRowStretch(4, 1);
    row->addLayout(grid);

    grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Keep")), 0, 0);
    m_reduceSlider = new QSlider(Qt::Horizontal);
    m_reduceSlider->setObjectName(QStringLiteral("reduceSlider"));
    m_reduceSlider->setRange(1, 100);
    m_reduceSlider->setValue(100);
    m_reduceSlider->setMinimumWidth(220);
    grid->addWidget(m_reduceSlider, 0, 1);
    auto* percent = new QLabel(QStringLiteral("100%"));
    percent->setFixedWidth(percent->fontMetrics().horizontalAdvance(QStringLiteral("000%")));
    grid->addWidget(percent, 0, 2);
    grid->addWidget(new QLabel(tr("Triangles")), 1, 0);
    m_reduceTarget = new QSpinBox();
    m_reduceTarget->setObjectName(QStringLiteral("reduceTarget"));
    m_reduceTarget->setKeyboardTracking(false);
    grid->addWidget(m_reduceTarget, 1, 1, 1, 2);
    m_reduceResult = new QLabel();
    m_reduceResult->setObjectName(QStringLiteral("reduceResult"));
    grid->addWidget(m_reduceResult, 2, 0, 1, 3);
    grid->setRowStretch(3, 1);
    row->addLayout(grid);

    auto* column = new QVBoxLayout();
    m_reduceNormals = new QCheckBox(tr("Smooth Normals"));
    m_reduceNormals->setToolTip(tr("Recomputes the normals of the faces left, so the shading follows the new shape"));
    m_reduceNormals->setChecked(true);
    m_reduceJoints = new QCheckBox(tr("Keep Joints"));
    m_reduceJoints->setToolTip(tr("Keeps the edges where two bones meet, so the model bends as before. "
                                  "Off, more triangles go and the vertex left keeps its own bone."));
    m_reduceJoints->setChecked(true);
    m_reduceWireframe = new QCheckBox(tr("Show Wireframe"));
    auto* reset = new QPushButton(tr("Reset"));
    reset->setToolTip(tr("Back to the triangles this reduction started from"));
    for (QWidget* widget : std::initializer_list<QWidget*>{ m_reduceNormals, m_reduceJoints, m_reduceWireframe, reset }) column->addWidget(widget);
    auto* help = new QLabel(tr("UV seams, the borders of the chosen faces and other textures are kept."));
    help->setWordWrap(true);
    help->setMaximumWidth(240);
    column->addWidget(help);
    column->addStretch(1);
    row->addLayout(column);

    // a drag is reduced once it rests for a moment
    m_reduceTimer = new QTimer(this);
    m_reduceTimer->setSingleShot(true);
    m_reduceTimer->setInterval(kReduceDelayMs);
    connect(m_reduceTimer, &QTimer::timeout, this, &ModelViewerWindow::applyReduce);
    // another choice starts a new reduction from the model as it is
    auto newChoice = [this]() {
        m_reduceBase.reset();
        m_reduceMade.reset();
        showReduce();
    };
    connect(m_reducePart, &QComboBox::currentIndexChanged, this, [this, newChoice]() {
        fillReduceSubModels();
        newChoice();
    });
    connect(m_reduceSubModel, &QComboBox::currentIndexChanged, this, newChoice);
    connect(m_reduceTexture, &QComboBox::currentIndexChanged, this, newChoice);
    connect(m_reduceSlider, &QSlider::valueChanged, this, [this, percent](int value) {
        percent->setText(QStringLiteral("%1%").arg(value));
        m_reduceKeep = value / 100.0f;
        const QSignalBlocker block(m_reduceTarget);
        m_reduceTarget->setValue(std::max(1, static_cast<int>(std::lround(m_reduceTarget->maximum() * m_reduceKeep))));
        m_reduceTimer->start();
    });
    connect(m_reduceTarget, &QSpinBox::valueChanged, this, [this, percent](int value) {
        m_reduceKeep = static_cast<float>(value) / std::max(1, m_reduceTarget->maximum());
        const QSignalBlocker block(m_reduceSlider);
        m_reduceSlider->setValue(std::max(1, static_cast<int>(std::lround(m_reduceKeep * 100.0f))));
        percent->setText(QStringLiteral("%1%").arg(m_reduceSlider->value()));
        m_reduceTimer->start();
    });
    for (QCheckBox* check : { m_reduceNormals, m_reduceJoints })
        connect(check, &QCheckBox::toggled, this, [this]() {
            if (m_reduceBase) m_reduceTimer->start();
        });
    connect(reset, &QPushButton::clicked, this, [this]() { m_reduceSlider->setValue(100); });
    // the same switch as Model Display's
    for (const auto& [check, member] : m_displayChecks)
        if (member == &StudioModelView::Display::wireframeOverlay)
        {
            connect(m_reduceWireframe, &QCheckBox::toggled, check, &QCheckBox::setChecked);
            connect(check, &QCheckBox::toggled, m_reduceWireframe, &QCheckBox::setChecked);
        }
    return panel;
}

void ModelViewerWindow::fillReduceSubModels()
{
    const QSignalBlocker block(m_reduceSubModel);
    m_reduceSubModel->clear();
    const Asset* shown = asset();
    const int part = m_reducePart->currentIndex() - 1;
    m_reduceSubModel->addItem(tr("All"));
    if (shown && part >= 0 && part < static_cast<int>(shown->model->bodyParts.size()))
    {
        const std::vector<StudioSubModel>& models = shown->model->bodyParts[part].models;
        for (size_t i = 0; i < models.size(); ++i)
            m_reduceSubModel->addItem(models[i].name.empty() ? tr("Submodel %1").arg(i + 1) : QString::fromStdString(models[i].name));
    }
    m_reduceSubModel->setEnabled(part >= 0);
}

void ModelViewerWindow::showReduce()
{
    const Asset* shown = asset();
    if (!shown) return;
    // undone, or edited in another panel: what is shown now is where the next reduction starts
    if (!m_reducing && m_reduceBase && shown->model != m_reduceMade)
    {
        m_reduceBase.reset();
        m_reduceMade.reset();
    }
    const StudioModel& from = m_reduceBase ? *m_reduceBase : *shown->model;
    const int part = m_reducePart->currentIndex() - 1;
    const int subModel = part >= 0 ? m_reduceSubModel->currentIndex() - 1 : -1;
    const int texture = m_reduceTexture->currentIndex() - 1;
    const int before = CountStudioTriangles(from, part, subModel, texture);
    m_reduceCount->setText(tr("Chosen: %1 triangles, model: %2").arg(before).arg(CountStudioTriangles(*shown->model, -1, -1, -1)));
    if (!m_reduceBase)
    {
        {
            const QSignalBlocker block(m_reduceTarget);
            m_reduceTarget->setRange(1, std::max(1, before));
            m_reduceTarget->setValue(std::max(1, before));
        }
        // back at full size; with nothing to start from this reduces nothing
        m_reduceKeep = 1.0f;
        m_reduceSlider->setValue(100);
        m_reduceResult->clear();
    }
    // studiomdl and the engine stop at these per submodel; over them the count turns red
    int vertices = 0, triangles = 0;
    for (int p = 0; p < static_cast<int>(shown->model->bodyParts.size()); ++p)
        for (const StudioSubModel& sub : shown->model->bodyParts[p].models)
        {
            vertices = std::max(vertices, static_cast<int>(sub.vertices.size()));
            int count = 0;
            for (const StudioMesh& mesh : sub.meshes) count += static_cast<int>(mesh.triangles.size() / 3);
            triangles = std::max(triangles, count);
        }
    const bool over = vertices > kMaxStudioVertices || triangles > kMaxStudioTriangles;
    m_reduceCount->setStyleSheet(over ? QStringLiteral("color: #d04040;") : QString());
}

void ModelViewerWindow::applyReduce()
{
    Asset* shown = asset();
    if (m_filling || !shown) return;
    // nothing to undo at full size before anything was reduced
    if (!m_reduceBase && m_reduceKeep >= 1.0f) return;
    if (!m_reduceBase)
    {
        m_reduceBase = shown->model;
        ++m_reduceStep;
    }
    const std::shared_ptr<StudioModel> base = m_reduceBase;
    const int part = m_reducePart->currentIndex() - 1;
    const int subModel = part >= 0 ? m_reduceSubModel->currentIndex() - 1 : -1;
    const int texture = m_reduceTexture->currentIndex() - 1;
    const float keep = m_reduceKeep;
    const bool normals = m_reduceNormals->isChecked(), joints = m_reduceJoints->isChecked();
    SimplifyResult result;
    m_reducing = true;
    editModel(tr("Reduce Polygons"), QStringLiteral("reduce %1").arg(m_reduceStep), [&](StudioModel& model) {
        model = *base;
        result = SimplifyStudioModel(model, part, subModel, texture, keep, normals && keep < 1.0f, joints);
    });
    m_reducing = false;
    m_reduceMade = asset() ? asset()->model : nullptr;
    m_reduceResult->setText(tr("%1 -> %2 triangles").arg(result.before).arg(result.after));
    showReduce();
}

QWidget* ModelViewerWindow::buildModelData()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* column = new QVBoxLayout();
    auto* eye = new QGroupBox(tr("Eye Position"));
    auto* eyeRow = new QHBoxLayout(eye);
    m_eyePosition = vectorEdit(true);
    eyeRow->addWidget(m_eyePosition.widget);
    column->addWidget(eye);
    auto boxPair = [this, column](const QString& title, VectorEdit& low, VectorEdit& high) {
        auto* box = new QGroupBox(title);
        auto* grid = new QGridLayout(box);
        low = vectorEdit(true);
        high = vectorEdit(true);
        grid->addWidget(new QLabel(tr("Min")), 0, 0);
        grid->addWidget(low.widget, 0, 1);
        grid->addWidget(new QLabel(tr("Max")), 1, 0);
        grid->addWidget(high.widget, 1, 1);
        column->addWidget(box);
    };
    boxPair(tr("Bounding Box"), m_boundsMin, m_boundsMax);
    boxPair(tr("Clipping Box"), m_clipMin, m_clipMax);
    column->addStretch(1);
    row->addLayout(column, 2);

    auto* flags = new QGroupBox(tr("Flags"));
    auto* flagRow = new QHBoxLayout(flags);
    QVBoxLayout* flagColumn = nullptr;
    for (int bit = 0; bit < static_cast<int>(std::size(kModelFlags)); ++bit)
    {
        if (bit == 0 || bit == 6)
        {
            if (flagColumn) flagColumn->addStretch(1);
            flagColumn = new QVBoxLayout();
            flagRow->addLayout(flagColumn);
        }
        auto* box = new QCheckBox(tr(kModelFlags[bit]));
        flagColumn->addWidget(box);
        m_modelFlags.emplace_back(box, 1 << bit);
    }
    flagColumn->addStretch(1);
    row->addWidget(flags, 1);
    return panel;
}

QWidget* ModelViewerWindow::buildBones()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    m_boneCombo = new QComboBox();
    m_boneCombo->setObjectName(QStringLiteral("bones"));
    grid->addWidget(m_boneCombo, 0, 0, 1, 2);
    m_highlightBone = new QCheckBox(tr("Highlight Bone"));
    grid->addWidget(m_highlightBone, 1, 0, 1, 2);
    grid->addWidget(new QLabel(tr("# Root Bones")), 2, 0);
    m_rootBones = number();
    grid->addWidget(m_rootBones, 2, 1);
    grid->addWidget(new QLabel(tr("Bone Name")), 3, 0);
    m_boneName = new QLineEdit();
    m_boneName->setMaxLength(31);
    grid->addWidget(m_boneName, 3, 1);
    grid->addWidget(new QLabel(tr("Parent Bone")), 4, 0);
    m_parentBone = new QLineEdit();
    m_parentBone->setReadOnly(true);
    grid->addWidget(m_parentBone, 4, 1);
    grid->setRowStretch(5, 1);
    row->addLayout(grid, 1);

    grid = new QGridLayout();
    const std::pair<QString, VectorEdit*> values[] = { { tr("Position"), &m_bonePosition },
                                                       { tr("Position Scale"), &m_bonePositionScale },
                                                       { tr("Rotation"), &m_boneRotation },
                                                       { tr("Rotation Scale"), &m_boneRotationScale } };
    int line = 0;
    for (const auto& [text, edit] : values)
    {
        grid->addWidget(new QLabel(text), line, 0);
        *edit = vectorEdit(true);
        for (QDoubleSpinBox* spin : edit->axis) spin->setDecimals(4);
        grid->addWidget(edit->widget, line++, 1);
    }
    grid->setRowStretch(line, 1);
    row->addLayout(grid, 2);

    connect(m_boneCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showBone);
    connect(m_highlightBone, &QCheckBox::toggled, this, &ModelViewerWindow::applyHighlight);
    return panel;
}

QWidget* ModelViewerWindow::buildControllers()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Controller")), 0, 0);
    m_controllerCombo = new QComboBox();
    m_controllerCombo->setObjectName(QStringLiteral("controllers"));
    grid->addWidget(m_controllerCombo, 0, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Value")), 1, 0);
    m_controllerSlider = new QSlider(Qt::Horizontal);
    m_controllerSlider->setObjectName(QStringLiteral("controller"));
    m_controllerSlider->setRange(0, kControllerSteps);
    grid->addWidget(m_controllerSlider, 1, 1);
    m_controllerSpin = doubleSpin(-360.0, 360.0);
    grid->addWidget(m_controllerSpin, 1, 2);
    grid->addWidget(new QLabel(tr("Start")), 2, 0);
    m_controllerStart = doubleSpin(-100000.0, 100000.0);
    grid->addWidget(m_controllerStart, 2, 1, 1, 2);
    grid->addWidget(new QLabel(tr("End")), 3, 0);
    m_controllerEnd = doubleSpin(-100000.0, 100000.0);
    grid->addWidget(m_controllerEnd, 3, 1, 1, 2);
    grid->addWidget(new QLabel(tr("Bone")), 4, 0);
    m_controllerBone = new QComboBox();
    grid->addWidget(m_controllerBone, 4, 1, 1, 2);
    // left-aligned lists would shrink to the shortest name
    for (QWidget* wide : std::initializer_list<QWidget*>{ m_controllerCombo, m_controllerBone }) wide->setMinimumWidth(220);
    m_controllerSlider->setMinimumWidth(140);
    grid->setRowStretch(5, 1);
    grid->setColumnStretch(1, 1);
    row->addLayout(grid, 2);
    row->addStretch(1);

    grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Rest")), 0, 0);
    m_controllerRest = new QSpinBox();
    m_controllerRest->setRange(0, 255);
    grid->addWidget(m_controllerRest, 0, 1);
    grid->addWidget(new QLabel(tr("Index")), 1, 0);
    m_controllerIndex = new QComboBox();
    for (int i = 0; i < 4; ++i) m_controllerIndex->addItem(tr("Controller %1").arg(i));
    for (int i = 0; i < 4; ++i) m_controllerIndex->addItem(tr("Mouth %1").arg(i));

    grid->addWidget(m_controllerIndex, 1, 1);
    grid->addWidget(new QLabel(tr("Axis")), 2, 0);
    m_controllerAxis = new QComboBox();
    m_controllerAxis->addItems({ QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z"), QStringLiteral("XR"), QStringLiteral("YR"), QStringLiteral("ZR") });

    grid->addWidget(m_controllerAxis, 2, 1);
    grid->setRowStretch(3, 1);
    row->addLayout(grid, 1);

    connect(m_controllerCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showController);
    connect(m_controllerSlider, &QSlider::valueChanged, this, [this](int steps) {
        const Asset* shown = asset();
        const int index = m_controllerCombo->currentIndex();
        if (!shown || index < 0 || index >= static_cast<int>(shown->controllers.size())) return;
        const StudioBoneController& picked = shown->model->controllers[index];
        setControllerValue(picked.start + (picked.end - picked.start) * steps / kControllerSteps);
    });
    connect(m_controllerSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double value) { setControllerValue(static_cast<float>(value)); });
    return panel;
}

QWidget* ModelViewerWindow::buildAttachments()
{
    auto* panel = new QWidget();
    auto* layout = new QVBoxLayout(panel);
    auto* row = new QHBoxLayout();
    auto* column = new QVBoxLayout();
    m_attachmentCombo = new QComboBox();
    m_attachmentCombo->setObjectName(QStringLiteral("attachments"));
    column->addWidget(m_attachmentCombo);
    auto* buttons = new QHBoxLayout();
    auto* add = new QPushButton(QStringLiteral("+"));
    add->setObjectName(QStringLiteral("addAttachment"));
    add->setToolTip(tr("Add New Attachment"));
    auto* remove = new QPushButton(QStringLiteral("-"));
    remove->setObjectName(QStringLiteral("removeAttachment"));
    remove->setToolTip(tr("Remove Current Attachment"));
    for (QPushButton* button : { add, remove }) button->setMaximumWidth(30);
    m_placeAttachment = new QPushButton(tr("Place on Model"));
    m_placeAttachment->setObjectName(QStringLiteral("placeAttachment"));
    m_placeAttachment->setToolTip(tr("Click the model to put the current attachment there; dragging still turns the view"));
    m_placeAttachment->setCheckable(true);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addWidget(m_placeAttachment, 1);
    column->addLayout(buttons);
    m_highlightAttachment = new QCheckBox(tr("Highlight Attachment"));
    column->addWidget(m_highlightAttachment);
    m_attachmentLimit = new QLabel();
    m_attachmentLimit->setObjectName(QStringLiteral("attachmentLimit"));
    m_attachmentLimit->setStyleSheet(QStringLiteral("color: #e53935; font-weight: bold;"));
    m_attachmentLimit->setWordWrap(true);
    m_attachmentLimit->hide();
    column->addWidget(m_attachmentLimit);
    column->addStretch(1);
    row->addLayout(column, 1);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Name")), 0, 0);
    m_attachmentName = new QLineEdit();
    m_attachmentName->setMaxLength(31);
    grid->addWidget(m_attachmentName, 0, 1);
    grid->addWidget(new QLabel(tr("Bone")), 1, 0);
    m_attachmentBone = new QComboBox();
    grid->addWidget(m_attachmentBone, 1, 1);
    grid->addWidget(new QLabel(tr("Origin")), 2, 0);
    m_attachmentOrigin = vectorEdit(true);
    grid->addWidget(m_attachmentOrigin.widget, 2, 1);
    grid->setRowStretch(3, 1);
    row->addLayout(grid, 2);
    layout->addLayout(row, 1);
    auto* qc = new QGroupBox(tr("QC String"));
    auto* qcLayout = new QVBoxLayout(qc);
    m_attachmentQc = new QLineEdit();
    m_attachmentQc->setReadOnly(true);
    qcLayout->addWidget(m_attachmentQc);
    layout->addWidget(qc);
    connect(m_attachmentCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showAttachment);
    connect(m_highlightAttachment, &QCheckBox::toggled, this, &ModelViewerWindow::applyHighlight);
    connect(add, &QPushButton::clicked, this, [this]() {
        const int bone = std::max(0, m_boneCombo->currentIndex());
        editModel(tr("Add New Attachment"), QString(), [bone](StudioModel& model) {
            StudioAttachment made;
            made.bone = std::min(bone, std::max(0, static_cast<int>(model.bones.size()) - 1));
            model.attachments.push_back(made);
        });
        m_attachmentCombo->setCurrentIndex(m_attachmentCombo->count() - 1);
        // the next click places it
        m_highlightAttachment->setChecked(true);
        m_placeAttachment->setChecked(true);
    });
    connect(remove, &QPushButton::clicked, this, [this]() {
        const int index = m_attachmentCombo->currentIndex();
        editModel(tr("Remove Current Attachment"), QString(), [index](StudioModel& model) {
            if (index >= 0 && index < static_cast<int>(model.attachments.size())) model.attachments.erase(model.attachments.begin() + index);
        });
    });
    connect(m_placeAttachment, &QPushButton::toggled, m_view, &StudioModelView::setSurfacePicking);
    connect(m_view, &StudioModelView::surfacePicked, this, [this](int bone, const QVector3D& position) {
        const int index = m_attachmentCombo->currentIndex();
        if (!m_placeAttachment->isChecked() || index < 0) return;
        editModel(tr("Place on Model"), QString(), [index, bone, position](StudioModel& model) {
            if (index >= static_cast<int>(model.attachments.size())) return;
            model.attachments[index].bone = bone;
            model.attachments[index].origin = aiVector3D(position.x(), position.y(), position.z());
        });
    });
    return panel;
}

QWidget* ModelViewerWindow::buildHitboxes()
{
    auto* panel = new QWidget();
    auto* layout = new QVBoxLayout(panel);
    auto* row = new QHBoxLayout();
    auto* column = new QVBoxLayout();
    m_hitboxCombo = new QComboBox();
    m_hitboxCombo->setObjectName(QStringLiteral("hitboxes"));
    column->addWidget(m_hitboxCombo);
    m_highlightHitbox = new QCheckBox(tr("Highlight Hitbox"));
    column->addWidget(m_highlightHitbox);
    column->addStretch(1);
    row->addLayout(column, 1);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Bone")), 0, 0);
    m_hitboxBone = new QComboBox();
    grid->addWidget(m_hitboxBone, 0, 1);
    grid->addWidget(new QLabel(tr("Hitgroup")), 1, 0);
    m_hitboxGroup = new QSpinBox();
    m_hitboxGroup->setRange(-1000, 1000);
    grid->addWidget(m_hitboxGroup, 1, 1);
    grid->addWidget(new QLabel(tr("Minimum")), 2, 0);
    m_hitboxMin = vectorEdit(true);
    grid->addWidget(m_hitboxMin.widget, 2, 1);
    grid->addWidget(new QLabel(tr("Maximum")), 3, 0);
    m_hitboxMax = vectorEdit(true);
    grid->addWidget(m_hitboxMax.widget, 3, 1);
    grid->setRowStretch(4, 1);
    row->addLayout(grid, 2);
    layout->addLayout(row, 1);
    auto* qc = new QGroupBox(tr("QC String"));
    auto* qcLayout = new QVBoxLayout(qc);
    m_hitboxQc = new QLineEdit();
    m_hitboxQc->setReadOnly(true);
    qcLayout->addWidget(m_hitboxQc);
    layout->addWidget(qc);
    connect(m_hitboxCombo, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::showHitbox);
    connect(m_highlightHitbox, &QCheckBox::toggled, this, &ModelViewerWindow::applyHighlight);
    return panel;
}

namespace
{
// the rig panel's colourings, in its list's order
enum RigColouring { RigOff, RigBone, RigAllBones, RigStray, RigStretch, RigAgainstOriginal };
}

QWidget* ModelViewerWindow::buildRig()
{
    auto* panel = new QWidget();
    auto* row = new QHBoxLayout(panel);
    auto* grid = new QGridLayout();
    grid->addWidget(new QLabel(tr("Colour")), 0, 0);
    m_rigMode = new QComboBox();
    m_rigMode->setObjectName(QStringLiteral("rigMode"));
    m_rigMode->addItems({ tr("Off"), tr("Selected Bone"), tr("All Bones"), tr("Stray Vertices"), tr("Stretch in Sequence") });
#ifdef ENABLE_AUTORIG
    m_rigMode->addItem(QStringLiteral("Against Original Rigging"));
#endif
    grid->addWidget(m_rigMode, 0, 1);
    grid->addWidget(new QLabel(tr("Bone")), 1, 0);
    m_rigBone = new QComboBox();
    m_rigBone->setObjectName(QStringLiteral("rigBone"));
    m_rigBone->setMinimumWidth(220);
    grid->addWidget(m_rigBone, 1, 1);
    m_rigPick = new QPushButton(tr("Pick on Model"));
    m_rigPick->setObjectName(QStringLiteral("rigPick"));
    m_rigPick->setToolTip(tr("Click the model to choose the bone of the vertex nearest the click; dragging still turns the view"));
    m_rigPick->setCheckable(true);
    grid->addWidget(m_rigPick, 2, 1);
    m_rigSkeleton = new QCheckBox(tr("Show Skeleton"));
    m_rigSkeleton->setToolTip(tr("The chosen bone red, the bones under it green, the rest blue"));
    m_rigSkeleton->setChecked(true);
    grid->addWidget(m_rigSkeleton, 3, 1);
    grid->setRowStretch(4, 1);
    grid->setColumnStretch(1, 1);
    row->addLayout(grid, 1);

    auto* column = new QVBoxLayout();
#ifdef ENABLE_AUTORIG
    auto* original = new QHBoxLayout();
    auto* pickOriginal = new QPushButton(QStringLiteral("Original Rigging..."));
    pickOriginal->setToolTip(QStringLiteral("The same mesh with the rigging it should have, such as the model before Auto-Rig"));
    original->addWidget(pickOriginal);
    m_rigOriginalName = new QLabel(QStringLiteral("None"));
    original->addWidget(m_rigOriginalName, 1);
    column->addLayout(original);
    connect(pickOriginal, &QPushButton::clicked, this, [this]() {
        const Asset* shown = asset();
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Original Rigging"), shown ? QFileInfo(shown->path).absolutePath() : QString(),
                                                          QStringLiteral("Studio models (*.mdl)"));
        if (!path.isEmpty()) setOriginalRigging(path);
    });
#endif
    m_rigSummary = new QLabel();
    m_rigSummary->setObjectName(QStringLiteral("rigSummary"));
    m_rigSummary->setWordWrap(true);
    m_rigSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_rigSummary->setMinimumWidth(260);
    column->addWidget(m_rigSummary);
    column->addStretch(1);
    row->addLayout(column, 2);

    connect(m_rigMode, &QComboBox::currentIndexChanged, this, &ModelViewerWindow::applyRigPaint);
    connect(m_rigSkeleton, &QCheckBox::toggled, this, &ModelViewerWindow::applyRigPaint);
    connect(m_rigBone, &QComboBox::currentIndexChanged, this, [this](int bone) {
        // the Bones panel shows the same bone
        if (bone >= 0 && bone < m_boneCombo->count()) m_boneCombo->setCurrentIndex(bone);
        applyRigPaint();
    });
    // one click picks for the rig panel or places an attachment, not both
    connect(m_rigPick, &QPushButton::toggled, this, [this](bool on) {
        if (on) m_placeAttachment->setChecked(false);
        m_view->setSurfacePicking(on || m_placeAttachment->isChecked());
    });
    connect(m_placeAttachment, &QPushButton::toggled, this, [this](bool on) {
        if (on) m_rigPick->setChecked(false);
    });
    connect(m_view, &StudioModelView::surfacePicked, this, [this](int bone) {
        if (!m_rigPick->isChecked() || bone < 0 || bone >= m_rigBone->count()) return;
        if (m_rigMode->currentIndex() == RigOff) m_rigMode->setCurrentIndex(RigBone);
        m_rigBone->setCurrentIndex(bone);
    });
    applyRigPaint();
    return panel;
}

#ifdef ENABLE_AUTORIG
bool ModelViewerWindow::setOriginalRigging(const QString& path)
{
    auto loaded = std::make_shared<StudioModel>();
    if (!loaded->Load(path.toStdString()))
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not read %1: %2").arg(QDir::toNativeSeparators(path), QString::fromStdString(loaded->GetError())));
        return false;
    }
    m_rigOriginal = loaded;
    m_rigOriginalName->setText(QFileInfo(path).fileName());
    m_rigOriginalName->setToolTip(QDir::toNativeSeparators(path));
    if (m_rigMode->currentIndex() != RigAgainstOriginal)
        m_rigMode->setCurrentIndex(RigAgainstOriginal);
    else
        applyRigPaint();
    return true;
}
#endif

void ModelViewerWindow::fillRigBones()
{
    const Asset* shown = asset();
    const int was = m_rigBone->currentIndex();
    const QSignalBlocker block(m_rigBone);
    m_rigBone->clear();
    if (!shown) return;
    const StudioModel& data = *shown->model;
    const std::vector<int> counts = CountBoneVertices(data, &shown->body);
    for (size_t i = 0; i < data.bones.size(); ++i)
        m_rigBone->addItem(tr("%1 - %2 vertices").arg(indexed(data.bones[i].name, static_cast<int>(i))).arg(counts[i]));
    m_rigBone->setCurrentIndex(std::clamp(was, 0, m_rigBone->count() - 1));
}

void ModelViewerWindow::applyRigPaint()
{
    if (!m_rigMode || !m_rigBone) return;
    const Asset* shown = asset();
    const int mode = m_rigMode->currentIndex();
    const int bone = m_rigBone->currentIndex();
    m_view->setSkeletonFocus(shown && mode != RigOff && m_rigSkeleton->isChecked() ? bone : -1);
    if (!shown || mode == RigOff)
    {
        m_view->setVertexPaint({});
        m_rigSummary->setText(tr("Choose a colouring to see which bone moves each vertex."));
        return;
    }
    const StudioModel& data = *shown->model;
    StudioModelView::VertexPaint paint(data.bodyParts.size());
    for (size_t p = 0; p < data.bodyParts.size(); ++p)
        for (const StudioSubModel& sub : data.bodyParts[p].models) paint[p].emplace_back(sub.vertices.size(), QVector4D());
    // colour of each vertex shown from its place and bone; the counts are of what is shown
    auto each = [&](const std::function<QVector4D(size_t, size_t, size_t, int)>& colourOf) {
        for (size_t p = 0; p < data.bodyParts.size(); ++p)
            for (size_t m = 0; m < data.bodyParts[p].models.size(); ++m)
            {
                const int chosen = p < shown->body.size() ? shown->body[p] : 0;
                if (static_cast<int>(m) != std::clamp(chosen, 0, static_cast<int>(data.bodyParts[p].models.size()) - 1)) continue;
                const StudioSubModel& sub = data.bodyParts[p].models[m];
                for (size_t v = 0; v < sub.vertices.size() && v < sub.vertexBones.size(); ++v) paint[p][m][v] = colourOf(p, m, v, sub.vertexBones[v]);
            }
    };
    auto rgba = [](const QColor& colour, float amount) { return QVector4D(colour.redF(), colour.greenF(), colour.blueF(), amount); };
    auto boneName = [&data](int b) { return b >= 0 && b < static_cast<int>(data.bones.size()) ? QString::fromStdString(data.bones[b].name) : QString(); };
    const std::vector<int> counts = CountBoneVertices(data, &shown->body);
    QString summary;

    if (mode == RigBone)
    {
        each([&](size_t, size_t, size_t, int b) { return b == bone ? rgba(QColor(255, 40, 40), 0.9f) : QVector4D(); });
        summary = bone >= 0 && bone < static_cast<int>(counts.size()) ? tr("%1 moves %2 vertices, shown red.").arg(boneName(bone)).arg(counts[bone]) : QString();
    }
    else if (mode == RigAllBones)
    {
        // hues spread by the golden ratio, so neighbouring bones differ
        each([&](size_t, size_t, size_t, int b) {
            return b < 0 ? QVector4D() : rgba(QColor::fromHsvF(std::fmod(b * 0.618034f, 1.0f), 0.8f, 1.0f), 0.85f);
        });
        const auto used = std::count_if(counts.begin(), counts.end(), [](int n) { return n > 0; });
        summary = tr("%1 of %2 bones move vertices, each in a colour of its own.").arg(used).arg(counts.size());
    }
    else if (mode == RigStray)
    {
        const StudioPerVertex<bool> stray = FindStrayVertices(data);
        std::vector<int> perBone(data.bones.size(), 0);
        int total = 0;
        each([&](size_t p, size_t m, size_t v, int b) {
            if (!stray[p][m][v]) return QVector4D();
            ++total;
            if (b >= 0 && b < static_cast<int>(perBone.size())) ++perBone[b];
            return rgba(QColor(255, 220, 0), 1.0f);
        });
        if (total == 0)
            summary = tr("No stray vertices: every bone's vertices are one piece in each submodel.");
        else
        {
            std::vector<int> order(perBone.size());
            std::iota(order.begin(), order.end(), 0);
            std::sort(order.begin(), order.end(), [&](int a, int b) { return perBone[a] > perBone[b]; });
            QStringList worst;
            for (int b : order)
                if (perBone[b] > 0 && worst.size() < 6) worst << QStringLiteral("%1 (%2)").arg(boneName(b)).arg(perBone[b]);
            summary = tr("%1 stray vertices, shown yellow: cut off from the rest of their bone and lying on other bones. Most on: %2")
                          .arg(total)
                          .arg(worst.join(QStringLiteral(", ")));
        }
    }
    else if (mode == RigStretch)
    {
        if (data.sequences.empty())
            summary = tr("The model has no sequence to measure.");
        else
        {
            const int sequence = std::clamp(shown->sequence, 0, static_cast<int>(data.sequences.size()) - 1);
            const StudioPerVertex<float> stretch = MeasureStretch(data, sequence);
            float most = 0.0f;
            int mostBone = -1;
            each([&](size_t p, size_t m, size_t v, int b) {
                const float s = stretch[p][m][v];
                if (s > most) most = s, mostBone = b;
                // joints of a rigid rig bend some anyway: blue from a sixth of an edge, red from a whole edge
                constexpr float kFrom = 0.15f, kTo = 1.0f;
                if (s < kFrom) return QVector4D();
                const float t = std::clamp((s - kFrom) / (kTo - kFrom), 0.0f, 1.0f);
                return rgba(QColor::fromHsvF((1.0f - t) * 240.0f / 360.0f, 1.0f, 1.0f), 0.9f);
            });
            summary = most < 0.15f ? tr("Nothing stretches much in %1.").arg(QString::fromStdString(data.sequences[sequence].name))
                                   : tr("Most stretched in %1: an edge by %2% of its length, at %3. Blue changes by a sixth of an edge, red by a whole edge or more.")
                                         .arg(QString::fromStdString(data.sequences[sequence].name))
                                         .arg(qRound(most * 100.0f))
                                         .arg(boneName(mostBone));
        }
    }
#ifdef ENABLE_AUTORIG
    else if (mode == RigAgainstOriginal)
    {
        if (!m_rigOriginal)
            summary = QStringLiteral("Pick the original rigging: the same mesh rigged as it should be.");
        else
        {
            const autorig::RigComparison compared = autorig::CompareRigging(data, *m_rigOriginal);
            if (!compared.error.empty())
                summary = QString::fromStdString(compared.error);
            else
            {
                int tally[4] = {};  // same bone, same limb, other limb, unmatched
                each([&](size_t p, size_t m, size_t v, int) {
                    switch (compared.agreement[p][m][v])
                    {
                    case autorig::RigSameBone: ++tally[0]; return rgba(QColor(60, 220, 60), 0.85f);
                    case autorig::RigSameLimb: ++tally[1]; return rgba(QColor(255, 210, 0), 0.9f);
                    case autorig::RigOtherLimb: ++tally[2]; return rgba(QColor(255, 40, 40), 0.95f);
                    default: ++tally[3]; return rgba(QColor(150, 150, 150), 0.6f);
                    }
                });
                const int matched = tally[0] + tally[1] + tally[2];
                auto share = [matched](int n) { return QString::number(matched ? 100.0 * n / matched : 0.0, 'f', 1); };
                summary = QStringLiteral("Green same bone %1%, yellow same limb %2%, red another limb %3%; grey: %4 vertices with no original vertex at their place.")
                              .arg(share(tally[0]), share(tally[1]), share(tally[2]))
                              .arg(tally[3]);
            }
        }
    }
#endif
    m_view->setVertexPaint(std::move(paint));
    m_rigSummary->setText(summary);
}

QWidget* ModelViewerWindow::buildConsole()
{
    auto* panel = new QWidget();
    auto* layout = new QVBoxLayout(panel);
    auto* top = new QHBoxLayout();
    auto* clear = new QPushButton(tr("Clear"));
    top->addWidget(clear);
    top->addStretch(1);
    layout->addLayout(top);
    auto* console = new QPlainTextEdit();
    console->setObjectName(QStringLiteral("console"));
    console->setReadOnly(true);
    console->setMaximumBlockCount(5000);
    VortigauntLog::addLogWidget(console);
    layout->addWidget(console, 1);
    connect(clear, &QPushButton::clicked, console, &QPlainTextEdit::clear);
    m_consolePanel = panel;
    return panel;
}

QWidget* ModelViewerWindow::buildTransform()
{
    // whole-model edits; each apply is one undo step
    auto* panel = new QWidget();
    auto* grid = new QGridLayout(panel);
    auto* mode = new QGroupBox(tr("Mode"));
    auto* modes = new QVBoxLayout(mode);
    m_rotateMode = new QRadioButton(tr("Rotate"));
    m_rotateMode->setChecked(true);
    m_scaleMode = new QRadioButton(tr("Scale"));
    m_scaleMode->setObjectName(QStringLiteral("scaleMode"));
    auto* moveMode = new QRadioButton(tr("Move"));
    m_doubleSideMode = new QRadioButton(tr("Double-Side Face"));
    m_doubleSideMode->setObjectName(QStringLiteral("doubleSideMode"));
    m_doubleSideMode->setToolTip(tr("Adds a reversed face behind the faces the engine hides from behind (backface culling); a thickness gives them depth, as Blender's Solidify does"));
    for (QRadioButton* button : { m_rotateMode, m_scaleMode, moveMode, m_doubleSideMode }) modes->addWidget(button);
    modes->addStretch(1);
    grid->addWidget(mode, 0, 0);

    auto* values = new QGroupBox(tr("Values"));
    auto* valueLayout = new QVBoxLayout(values);
    auto* pages = new QStackedWidget();
    m_rotateValues = vectorEdit(true, 360.0);
    auto* rotatePage = new QWidget();
    auto* rotateLayout = new QVBoxLayout(rotatePage);
    rotateLayout->addWidget(m_rotateValues.widget);
    rotateLayout->addStretch(1);
    pages->addWidget(rotatePage);
    auto* scalePage = new QWidget();
    auto* scaleLayout = new QVBoxLayout(scalePage);
    m_scaleValue = doubleSpin(0.001, 1000.0, 3);
    m_scaleValue->setObjectName(QStringLiteral("scaleValue"));
    m_scaleValue->setValue(1.0);
    scaleLayout->addWidget(m_scaleValue);
    const std::pair<QString, int> parts[] = { { tr("Scale Meshes"), StudioModel::ScaleMeshes },
                                              { tr("Scale Hitboxes"), StudioModel::ScaleHitboxes },
                                              { tr("Scale Sequence BBoxes"), StudioModel::ScaleSequenceBoxes },
                                              { tr("Scale Bones"), StudioModel::ScaleBones },
                                              { tr("Scale Eye Position"), StudioModel::ScaleEyePosition },
                                              { tr("Scale Attachments"), StudioModel::ScaleAttachments } };
    auto* partGrid = new QGridLayout();
    int place = 0;
    for (const auto& [text, part] : parts)
    {
        auto* box = new QCheckBox(text);
        box->setChecked(true);
        partGrid->addWidget(box, place % 3, place / 3);
        ++place;
        m_scaleParts.emplace_back(box, part);
    }
    scaleLayout->addLayout(partGrid);
    scaleLayout->addStretch(1);
    pages->addWidget(scalePage);
    m_moveValues = vectorEdit(true);
    auto* movePage = new QWidget();
    auto* moveLayout = new QVBoxLayout(movePage);
    moveLayout->addWidget(m_moveValues.widget);
    moveLayout->addStretch(1);
    pages->addWidget(movePage);
    auto* solidPage = new QWidget();
    auto* solidLayout = new QGridLayout(solidPage);
    solidLayout->addWidget(new QLabel(tr("Thickness")), 0, 0);
    m_solidThickness = doubleSpin(0.0, 64.0, 2);
    m_solidThickness->setObjectName(QStringLiteral("solidThickness"));
    m_solidThickness->setToolTip(tr("0 shows the same faces from behind; more pushes the back side inward and gives the model depth"));
    solidLayout->addWidget(m_solidThickness, 0, 1);
    solidLayout->addWidget(new QLabel(tr("Faces")), 1, 0);
    m_solidFaces = new QComboBox();
    m_solidFaces->setObjectName(QStringLiteral("solidFaces"));
    m_solidFaces->addItems({ tr("All Textures"), tr("Current Texture") });
    solidLayout->addWidget(m_solidFaces, 1, 1);
    m_solidRims = new QCheckBox(tr("Fill Rims"));
    m_solidRims->setToolTip(tr("Closes the open edges between the two sides when there is a thickness"));
    m_solidRims->setChecked(true);
    solidLayout->addWidget(m_solidRims, 2, 0, 1, 2);
    solidLayout->setRowStretch(3, 1);
    solidLayout->setColumnStretch(2, 1);
    pages->addWidget(solidPage);
    valueLayout->addWidget(pages);
    grid->addWidget(values, 0, 1);

    m_resetOnApply = new QCheckBox(tr("Reset values on apply"));
    m_resetOnApply->setChecked(true);
    grid->addWidget(m_resetOnApply, 1, 0, 1, 2);
    auto* apply = new QPushButton(tr("Apply"));
    apply->setObjectName(QStringLiteral("applyTransform"));
    grid->addWidget(apply, 2, 0, Qt::AlignLeft);
    grid->setRowStretch(3, 1);
    grid->setColumnStretch(2, 1);

    connect(m_rotateMode, &QRadioButton::toggled, this, [pages](bool on) { if (on) pages->setCurrentIndex(0); });
    connect(m_scaleMode, &QRadioButton::toggled, this, [pages](bool on) { if (on) pages->setCurrentIndex(1); });
    connect(moveMode, &QRadioButton::toggled, this, [pages](bool on) { if (on) pages->setCurrentIndex(2); });
    connect(m_doubleSideMode, &QRadioButton::toggled, this, [pages](bool on) { if (on) pages->setCurrentIndex(3); });
    connect(apply, &QPushButton::clicked, this, &ModelViewerWindow::applyTransform);
    return panel;
}

void ModelViewerWindow::applyTransform()
{
    if (m_rotateMode->isChecked())
    {
        const aiVector3D angles = m_rotateValues.value();
        editModel(tr("Rotate"), QString(), [angles](StudioModel& model) { model.Rotate(angles); });
    }
    else if (m_scaleMode->isChecked())
    {
        const float factor = static_cast<float>(m_scaleValue->value());
        int chosen = 0;
        for (const auto& [box, part] : m_scaleParts)
            if (box->isChecked()) chosen |= part;
        editModel(tr("Scale"), QString(), [factor, chosen](StudioModel& model) { model.Scale(factor, chosen); });
    }
    else if (m_doubleSideMode->isChecked())
    {
        const Asset* shown = asset();
        if (!shown) return;
        const int texture = m_solidFaces->currentIndex() == 1 ? m_textureCombo->currentIndex() : -1;
        if (m_solidFaces->currentIndex() == 1 && texture < 0) return;
        // try on a copy; a model past the limits stays unchanged
        auto made = std::make_shared<StudioModel>(*shown->model);
        int added = 0;
        std::string error;
        if (!made->MakeDoubleSided(static_cast<float>(m_solidThickness->value()), m_solidRims->isChecked(), texture, added, error))
        {
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Double-Side Face: %1").arg(QString::fromStdString(error)));
            QMessageBox::warning(this, tr("Double-Side Face"), tr("The model would pass the engine's limits; see the console."));
            return;
        }
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("Double-Side Face: %1 faces added").arg(added));
        if (added == 0) return;
        editModel(tr("Double-Side Face"), QString(), [made](StudioModel& model) { model = *made; });
    }
    else
    {
        const aiVector3D offset = m_moveValues.value();
        editModel(tr("Move"), QString(), [offset](StudioModel& model) { model.Move(offset); });
    }
    if (m_resetOnApply->isChecked())
    {
        m_rotateValues.set(aiVector3D());
        m_moveValues.set(aiVector3D());
        m_scaleValue->setValue(1.0);
    }
}

void ModelViewerWindow::importTexture()
{
    const Asset* shown = asset();
    const int index = m_textureCombo->currentIndex();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->textures.size())) return;
    const QString path = QFileDialog::getOpenFileName(this, tr("Import Texture"), QFileInfo(shown->path).absolutePath(), tr("Images (*.bmp *.png *.tga *.jpg)"));
    if (path.isEmpty()) return;
    StudioTexture picture;
    if (!textureFromImage(QImage(path), picture))
    {
        QMessageBox::warning(this, tr("Import Texture"), tr("Could not read %1 as a picture of 256 colours or fewer.").arg(QFileInfo(path).fileName()));
        return;
    }
    const QString name = QString::fromStdString(shown->model->textures[index].name);
    editModel(tr("Import Texture"), QString(), [index, picture, name](StudioModel& model) {
        if (model.ReplaceTexture(index, picture))
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1: UVs refitted to %2x%3").arg(name).arg(picture.width).arg(picture.height));
    });
}

void ModelViewerWindow::importAllTextures()
{
    const Asset* shown = asset();
    if (!shown) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Import All Textures"), QFileInfo(shown->path).absolutePath());
    if (folder.isEmpty()) return;
    // match images by texture name, as Export All Textures writes them
    std::vector<std::pair<int, StudioTexture>> found;
    const QFileInfoList files = QDir(folder).entryInfoList(QDir::Files);
    for (size_t i = 0; i < shown->model->textures.size(); ++i)
    {
        const QString base = QFileInfo(QString::fromStdString(shown->model->textures[i].name)).completeBaseName();
        for (const QFileInfo& file : files)
        {
            StudioTexture picture;
            if (file.completeBaseName().compare(base, Qt::CaseInsensitive) == 0 && textureFromImage(QImage(file.absoluteFilePath()), picture))
            {
                found.emplace_back(static_cast<int>(i), std::move(picture));
                break;
            }
        }
    }
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1 of %2 textures found in %3").arg(found.size()).arg(shown->model->textures.size()).arg(QDir::toNativeSeparators(folder)));
    if (found.empty()) return;
    editModel(tr("Import All Textures"), QString(), [found](StudioModel& model) {
        for (const auto& [index, picture] : found)
        {
            if (index < static_cast<int>(model.textures.size()) && model.ReplaceTexture(index, picture))
                VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1: UVs refitted to %2x%3")
                                                     .arg(QString::fromStdString(model.textures[index].name)).arg(picture.width).arg(picture.height));
        }
    });
}

bool ModelViewerWindow::isSoundEvent(int event)
{
    return event == 1004 || event == 1008 || event == 5004 || event == 1011 || event == 1012 || event == 1013;
}

int ModelViewerWindow::muzzleFlashAttachment(int event)
{
    return event == 5001 || event == 5011 || event == 5021 || event == 5031 ? (event - 5001) / 10 : -1;
}

QString ModelViewerWindow::findSound(const QString& modelPath, const QString& sound)
{
    // prefix characters the engine allows on sound names
    QString name = sound.trimmed();
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (!name.isEmpty() && QStringLiteral("*!#$%^&()<>?@").contains(name.front())) name.remove(0, 1);
    if (name.isEmpty()) return {};
    return findGameFile(modelPath, QStringLiteral("sound/") + name);
}

QString ModelViewerWindow::findGameFile(const QString& modelPath, const QString& relative)
{
    // search up from the model, then the game of a _downloads folder, then valve
    QDir at = QFileInfo(modelPath).absoluteDir();
    for (int up = 0; up < 6; ++up)
    {
        QStringList folders = { at.absolutePath() };
        static const QRegularExpression extra(QStringLiteral("_(downloads|addon|hd|lv)$"), QRegularExpression::CaseInsensitiveOption);
        QString game = at.dirName();
        game.remove(extra);
        QDir parent = at;
        if (parent.cdUp())
        {
            if (game != at.dirName()) folders << parent.filePath(game);
            folders << parent.filePath(QStringLiteral("valve"));
        }
        for (const QString& folder : folders)
        {
            const QString file = QDir(folder).filePath(relative);
            if (QFileInfo::exists(file)) return file;
        }
        if (!at.cdUp()) break;
    }
    return {};
}

void ModelViewerWindow::playEvents()
{
    const Asset* shown = asset();
    const int sequence = m_view->sequence(0);
    const float now = m_view->framePosition();
    if (sequence != m_soundSequence)
    {
        // start before frame 0 so its events play
        m_soundSequence = sequence;
        m_soundFrame = -1.0f;
    }
    const float before = m_soundFrame;
    m_soundFrame = now;
    if (!shown || !m_view->isPlaying() || now == before) return;
    if (sequence < 0 || sequence >= static_cast<int>(shown->model->sequences.size())) return;
    // from the last check, wrapping when the sequence loops
    auto passed = [before, now](int frame) { return before <= now ? (frame > before && frame <= now) : (frame > before || frame <= now); };
    for (const StudioEvent& event : shown->model->sequences[sequence].events)
    {
        if (!passed(event.frame)) continue;
        if (isSoundEvent(event.event) && m_playSounds->isChecked()) playSound(QString::fromStdString(event.options));
        if (muzzleFlashAttachment(event.event) >= 0) fireEffects(event);
    }
}

//TODO: this is a bit of a hack the engine doesn't have a way to specify which attachment to use for shells,
// so we just use the first one and hope it's right. and also add custom sprite support.
void ModelViewerWindow::fireEffects(const StudioEvent& event)
{
    const Asset* shown = asset();
    const StudioModelView::Display& display = m_view->display();
    if (!shown || (!display.muzzleFlashes && !display.shells)) return;
    const int attachment = muzzleFlashAttachment(event.event);
    if (display.muzzleFlashes)
    {
        const int type = QString::fromStdString(event.options).trimmed().toInt();
        const int index = type % 10 >= 0 && type % 10 <= 2 ? type % 10 : 0;
        const float scale = type / 10 != 0 ? (type / 10) * 0.1f : 0.5f;
        const QString sprite = QStringLiteral("sprites/muzzleflash%1.spr").arg(index + 1);
        const QString key = QFileInfo(shown->path).absolutePath() + QLatin1Char('|') + sprite;
        if (!m_flashPictures.contains(key))
        {
            std::vector<QImage> frames;
            const QString file = findGameFile(shown->path, sprite);
            SpriteLoader loader;
            try
            {
                if (!file.isEmpty() && loader.loadFile(file.toStdString()))
                    for (const SpriteFrame& frame : loader.getFrames())
                        if (!frame.image.isNull()) frames.push_back(frame.image);
            }
            catch (const std::exception&)
            {
            }
            if (frames.empty()) VortigauntLog::Vortigaunt_Printf(QStringLiteral("Muzzle flash sprite not found: %1").arg(sprite));
            m_flashPictures.insert(key, frames);
        }
        const std::vector<QImage>& frames = m_flashPictures[key];
        if (!frames.empty()) m_view->addFlash(attachment, frames[static_cast<size_t>(std::rand()) % frames.size()], scale);
    }
    if (display.shells && attachment == 0 && shown->model->attachments.size() > 1)
    {
        const QString name = QFileInfo(shown->path).completeBaseName().toLower();
        QStringList shells{ QStringLiteral("models/rshell.mdl"), QStringLiteral("models/shell.mdl") };
        static const QRegularExpression shotgun(QStringLiteral("m3|xm1014|shotgun|spas"));
        static const QRegularExpression pistol(QStringLiteral("glock|usp|p228|deagle|elite|fiveseven|9mmhandgun|357|pistol"));
        if (shotgun.match(name).hasMatch()) shells.prepend(QStringLiteral("models/shotgunshell.mdl"));
        else if (pistol.match(name).hasMatch()) shells.prepend(QStringLiteral("models/pshell.mdl"));
        const QString key = QFileInfo(shown->path).absolutePath() + QLatin1Char('|') + shells.front();
        if (!m_shellModels.contains(key))
        {
            std::shared_ptr<const StudioModel> found;
            for (const QString& shell : shells)
            {
                const QString file = findGameFile(shown->path, shell);
                auto model = std::make_shared<StudioModel>();
                if (!file.isEmpty() && model->Load(file.toStdString()))
                {
                    found = model;
                    break;
                }
            }
            m_shellModels.insert(key, found);
        }
        m_view->ejectShell(1, m_shellModels.value(key));
    }
}

void ModelViewerWindow::playSound(const QString& sound)
{
    const Asset* shown = asset();
    const QString file = shown ? findSound(shown->path, sound) : QString();
    if (file.isEmpty())
    {
        static QSet<QString> told;
        if (!told.contains(sound))
        {
            told.insert(sound);
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("Sound not found: %1").arg(sound));
        }
        return;
    }
    // one player per sound, deleted when done
    auto* effect = new QSoundEffect(this);
    effect->setSource(QUrl::fromLocalFile(file));
    connect(effect, &QSoundEffect::playingChanged, effect, [effect]() {
        if (!effect->isPlaying() && effect->status() == QSoundEffect::Ready) effect->deleteLater();
    });
    connect(effect, &QSoundEffect::statusChanged, effect, [effect]() {
        if (effect->status() == QSoundEffect::Error) effect->deleteLater();
    });
    effect->play();
    startMouth(file);
}

void ModelViewerWindow::startMouth(const QString& file)
{
    Asset* shown = asset();
    if (!shown || !m_moveMouth->isChecked()) return;
    bool hasMouth = false;
    for (const StudioBoneController& controller : shown->model->controllers) hasMouth = hasMouth || controller.index == 4;
    if (!hasMouth) return;
    std::vector<float> levels = mouthLevels(file);
    if (levels.empty()) return;
    if (m_mouthLevels.empty()) m_mouthRest = shown->controllers;
    m_mouthLevels = std::move(levels);
    m_mouthClock.start();
}

void ModelViewerWindow::moveMouth()
{
    if (m_mouthLevels.empty()) return;
    Asset* shown = asset();
    const qint64 step = m_mouthClock.elapsed() * kMouthSteps / 1000;
    if (!shown || step >= static_cast<qint64>(m_mouthLevels.size()) || shown->controllers.size() != m_mouthRest.size())
    {
        stopMouth();
        return;
    }
    const float level = m_mouthLevels[static_cast<size_t>(step)];
    for (size_t i = 0; i < shown->controllers.size() && i < shown->model->controllers.size(); ++i)
    {
        const StudioBoneController& controller = shown->model->controllers[i];
        if (controller.index == 4) shown->controllers[i] = controller.start + (controller.end - controller.start) * level;
    }
    m_view->setControllers(0, shown->controllers);
}

void ModelViewerWindow::stopMouth()
{
    if (m_mouthLevels.empty()) return;
    m_mouthLevels.clear();
    Asset* shown = asset();
    // the values set by hand come back
    if (shown && shown->controllers.size() == m_mouthRest.size())
    {
        shown->controllers = m_mouthRest;
        m_view->setControllers(0, shown->controllers);
    }
}

void ModelViewerWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!modelPaths(event->mimeData()).isEmpty()) event->acceptProposedAction();
}

void ModelViewerWindow::dropEvent(QDropEvent* event)
{
    const QStringList paths = modelPaths(event->mimeData());
    openPaths(paths, true);
    if (!paths.isEmpty()) event->acceptProposedAction();
}

ModelViewerWindow::Asset* ModelViewerWindow::asset()
{
    return m_current >= 0 && m_current < static_cast<int>(m_assets.size()) ? &m_assets[m_current] : nullptr;
}

bool ModelViewerWindow::load(const QString& path, const QStringList& joined)
{
    const QString whole = QFileInfo(path).absoluteFilePath();
    for (size_t i = 0; i < m_assets.size(); ++i)
        if (m_assets[i].path == whole)
        {
            m_tabs->setCurrentIndex(static_cast<int>(i));
            return true;
        }
    auto model = std::make_shared<StudioModel>();
    const QString suffix = QFileInfo(whole).suffix().toLower();
    const bool preview = suffix == QLatin1String("smd") || suffix == QLatin1String("qc");
    const bool read = suffix == QLatin1String("smd") ? model->LoadSmd(whole.toStdString())
                      : suffix == QLatin1String("qc") ? model->LoadQc(whole.toStdString())
                                                       : model->Load(whole.toStdString());
    if (!read)
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not read %1: %2").arg(QDir::toNativeSeparators(whole), QString::fromStdString(model->GetError())));
        return false;
    }
    if (preview)
    {
        if (!model->GetError().empty()) VortigauntLog::Vortigaunt_Printf(QStringLiteral("^3%1").arg(QString::fromStdString(model->GetError())));
        for (const QString& other : joined)
        {
            std::string warning;
            const bool added = model->AddSmd(QFileInfo(other).absoluteFilePath().toStdString(), warning);
            if (!warning.empty())
                VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1%2: %3").arg(added ? QStringLiteral("^3") : QStringLiteral("ERROR: "), QFileInfo(other).fileName(), QString::fromStdString(warning)));
        }
        fillPreviewTextures(*model);
        if (model->bodyParts.size() == 1 && model->bodyParts.front().models.front().vertices.empty())
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1 is an animation with no triangles; Show Bones draws its skeleton").arg(QFileInfo(whole).fileName()));
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("SMD and QC files are shown only; save the model by compiling its QC"));
    }
    if (model->fileVersion != 10)
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1 is a CSO model of version %2, opened and saved as version 10").arg(QFileInfo(whole).fileName()).arg(model->fileVersion));
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Model opened: %1 (%2 sequences, %3 textures)")
                                         .arg(QDir::toNativeSeparators(whole))
                                         .arg(model->sequences.size())
                                         .arg(model->textures.size()));
    if (model->attachments.size() > static_cast<size_t>(kStudioMaxAttachments))
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("^1GoldSrc supports at most %1 attachments: %2 has %3, Please decrease to 4 attachments. otherwise the engine will crash")
                                             .arg(kStudioMaxAttachments)
                                             .arg(QFileInfo(whole).fileName())
                                             .arg(model->attachments.size()));
    Asset added;
    added.path = whole;
    added.model = model;
    added.undo = new QUndoStack(this);
    m_undoGroup->addStack(added.undo);
    connect(added.undo, &QUndoStack::cleanChanged, this, [this, stack = added.undo]() {
        for (size_t i = 0; i < m_assets.size(); ++i)
            if (m_assets[i].undo == stack) updateTabTitle(static_cast<int>(i));
    });
    added.body.assign(model->bodyParts.size(), 0);
    added.controllers.assign(model->controllers.size(), 0.0f);
    m_assets.push_back(std::move(added));
    // the new tab becomes current; the first one is shown by hand
    const int index = m_tabs->addTab(QFileInfo(path).fileName());
    updateTabTitle(index);
    if (m_tabs->currentIndex() != index)
        m_tabs->setCurrentIndex(index);
    else
        showAsset(index);
    if (m_firstPersonViewModels->isChecked() && QFileInfo(path).fileName().startsWith(QStringLiteral("v_"), Qt::CaseInsensitive))
        m_cameraCombo->setCurrentIndex(1);
    if (const int unnamed = model->CountUnnamed())
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("^3%1 has %2 parts without a name; Edit > Name Unnamed Parts can name them")
                                             .arg(QFileInfo(whole).fileName())
                                             .arg(unnamed));
        if (!window()->testAttribute(Qt::WA_DontShowOnScreen)
            && QMessageBox::question(this, tr("Unnamed parts"),
                                     tr("%1 has %2 bones, sequences, textures or body parts without a name. Give them made-up names?").arg(QFileInfo(whole).fileName()).arg(unnamed))
                   == QMessageBox::Yes)
            nameUnnamed();
    }
    return true;
}

void ModelViewerWindow::fillPreviewTextures(StudioModel& model)
{
    for (StudioTexture& texture : model.textures)
    {
        if (texture.width > 0) continue;
        QImage picture;
        for (const std::string& folder : model.SourceFolders())
            if (picture.isNull()) picture = QImage(QDir(QString::fromStdString(folder)).filePath(QString::fromStdString(texture.name)));
        if (picture.isNull())
        {
            picture = QImage(64, 64, QImage::Format_Indexed8);
            picture.setColorTable({ qRgb(96, 96, 96), qRgb(160, 160, 160) });
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x) picture.setPixel(x, y, ((x / 8) + (y / 8)) & 1);
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("^3Texture not found beside the SMD or QC files: %1").arg(QString::fromStdString(texture.name)));
        }
        textureFromImage(picture, texture);
    }
}

bool ModelViewerWindow::loadSmds(const QStringList& paths)
{
    if (paths.isEmpty()) return false;
    // references first, so their pose makes the skeleton
    QStringList ordered;
    for (const QString& path : paths)
        if (StudioModel::SmdHasTriangles(QFileInfo(path).absoluteFilePath().toStdString())) ordered << path;
    for (const QString& path : paths)
        if (!ordered.contains(path)) ordered << path;
    return load(ordered.front(), ordered.mid(1));
}

bool ModelViewerWindow::addSmds(const QStringList& paths)
{
    Asset* shown = asset();
    if (!shown || paths.isEmpty()) return false;
    if (!shown->model->IsPreview())
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: SMD files join only a model opened from SMD or QC files"));
        return false;
    }
    auto model = std::make_shared<StudioModel>(*shown->model);
    int added = 0;
    for (const QString& path : paths)
    {
        std::string warning;
        const bool joined = model->AddSmd(QFileInfo(path).absoluteFilePath().toStdString(), warning);
        added += joined;
        if (!warning.empty())
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1%2: %3").arg(joined ? QStringLiteral("^3") : QStringLiteral("ERROR: "), QFileInfo(path).fileName(), QString::fromStdString(warning)));
        else if (joined)
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1 added to %2").arg(QFileInfo(path).fileName(), QFileInfo(shown->path).fileName()));
    }
    if (!added) return false;
    fillPreviewTextures(*model);
    const StudioModelView::ViewPlace place = m_view->viewPlace();
    const int sequence = m_view->sequence(0);
    shown->model = model;
    shown->undo->clear();
    shown->body.resize(model->bodyParts.size(), 0);
    shown->controllers.resize(model->controllers.size(), 0.0f);
    showAsset(m_current);
    m_view->setViewPlace(place);
    // a new animation plays at once
    if (model->sequences.size() > 1 && static_cast<int>(model->sequences.size()) - 1 != sequence)
        m_sequenceCombo->setCurrentIndex(static_cast<int>(model->sequences.size()) - 1);
    return true;
}

void ModelViewerWindow::openPaths(const QStringList& paths, bool joinShown)
{
    QStringList smds;
    for (const QString& path : paths)
    {
        if (QFileInfo(path).suffix().compare(QLatin1String("smd"), Qt::CaseInsensitive) == 0)
            smds << path;
        else
            load(path);
    }
    if (smds.isEmpty()) return;
    const Asset* shown = asset();
    if (joinShown && shown && shown->model->IsPreview())
        addSmds(smds);
    else
        loadSmds(smds);
}

void ModelViewerWindow::nameUnnamed()
{
    const Asset* shown = asset();
    if (!shown || !shown->model->CountUnnamed()) return;
    int named = 0;
    editModel(tr("Name Unnamed Parts"), QString(), [&named](StudioModel& model) { named = model.NameUnnamed(); });
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Named %1 unnamed parts").arg(named));
}

void ModelViewerWindow::closeAsset(int index)
{
    if (index < 0 || index >= static_cast<int>(m_assets.size()) || !confirmClose(index)) return;
    QUndoStack* undo = m_assets[index].undo;
    m_current = -1;
    m_assets.erase(m_assets.begin() + index);
    m_tabs->removeTab(index);
    showAsset(m_assets.empty() ? -1 : m_tabs->currentIndex());
    m_undoGroup->removeStack(undo);
    delete undo;
}

void ModelViewerWindow::showAsset(int index)
{
    const Filling filling(m_filling);
    stopMouth();
    m_current = index;
    m_view->clearModels();
    m_view->setVertexPaint({});
    m_view->setSkeletonFocus(-1);
    const Asset* shown = asset();
    m_undoGroup->setActiveStack(shown ? shown->undo : nullptr);
    QComboBox* combos[] = { m_sequenceCombo, m_eventCombo,      m_partCombo,      m_subModelCombo, m_skinCombo,      m_textureCombo, m_meshCombo,
                            m_boneCombo,     m_controllerCombo, m_controllerBone, m_attachmentCombo, m_attachmentBone, m_hitboxCombo,  m_hitboxBone,
                            m_uvTexture,     m_uvMesh,          m_reducePart,    m_reduceSubModel, m_reduceTexture, m_rigBone };
    {
        std::vector<std::unique_ptr<QSignalBlocker>> blocks;
        for (QComboBox* combo : combos)
        {
            blocks.push_back(std::make_unique<QSignalBlocker>(combo));
            combo->clear();
        }
        m_textureImage->clear();
        if (!shown)
        {
            setWindowTitle(tr("Model Viewer"));
            m_modelInfo.clear();
            m_uvEditor->setMeshes(StudioModel(), -1, -1);
            m_uvEditor->setPicture(QImage());
        }
        // with no model only the console is enabled
        for (QDockWidget* panel : m_edit->findChildren<QDockWidget*>()) panel->widget()->setEnabled(shown || panel->widget() == m_consolePanel);
        if (!shown) return;
        const StudioModel& data = *shown->model;
        updateTabTitle(m_current);
        m_view->addModel(shown->model);
        m_view->setSkin(0, shown->skin);
        m_view->setControllers(0, shown->controllers);
        m_view->setColormap(0, m_topSpin->value(), m_bottomSpin->value());
        for (size_t part = 0; part < shown->body.size(); ++part) m_view->setBody(0, static_cast<int>(part), shown->body[part]);
        m_view->setRestPose(0, m_poseCombo->currentIndex() == 1);
        applyPlacement();

        fillCombo(m_sequenceCombo, data.sequences, [&](size_t i) { return indexed(data.sequences[i].name, static_cast<int>(i)); });
        fillCombo(m_partCombo, data.bodyParts, [&](size_t i) { return QString::fromStdString(data.bodyParts[i].name); });
        fillCombo(m_skinCombo, data.skinFamilies, [&](size_t i) { return tr("Skin %1").arg(i + 1); });
        fillCombo(m_textureCombo, data.textures, [&](size_t i) { return textureLabel(data.textures[i]); });
        fillCombo(m_uvTexture, data.textures, [&](size_t i) { return textureLabel(data.textures[i]); });
        m_reducePart->addItem(tr("All"));
        fillCombo(m_reducePart, data.bodyParts, [&](size_t i) { return QString::fromStdString(data.bodyParts[i].name); });
        m_reduceTexture->addItem(tr("All"));
        fillCombo(m_reduceTexture, data.textures, [&](size_t i) { return textureLabel(data.textures[i]); });
        fillReduceSubModels();
        m_reduceBase.reset();
        m_reduceMade.reset();
        for (QComboBox* bones : { m_boneCombo, m_controllerBone, m_attachmentBone, m_hitboxBone })
            fillCombo(bones, data.bones, [&](size_t i) { return indexed(data.bones[i].name, static_cast<int>(i)); });
        fillCombo(m_controllerCombo, data.controllers, [&](size_t i) {
            return data.controllers[i].index == 4 ? tr("Mouth") : tr("Controller %1").arg(data.controllers[i].index);
        });
        fillCombo(m_attachmentCombo, data.attachments, [&](size_t i) {
            return data.attachments[i].name.empty() ? tr("Attachment %1").arg(i + 1) : QString::fromStdString(data.attachments[i].name);
        });
        fillCombo(m_hitboxCombo, data.hitboxes, [&](size_t i) { return tr("Hitbox %1").arg(i + 1); });
        m_skinCombo->setCurrentIndex(shown->skin);
    }
    const StudioModel& data = *shown->model;
    showModelData();

    m_view->fitView();
    const int sequence = std::clamp(shown->sequence, 0, std::max(0, static_cast<int>(data.sequences.size()) - 1));
    m_sequenceCombo->setCurrentIndex(sequence);
    showSequence(sequence);
    m_partCombo->setCurrentIndex(data.bodyParts.empty() ? -1 : 0);
    showPart(m_partCombo->currentIndex());
    m_textureCombo->setCurrentIndex(-1);
    m_textureCombo->setCurrentIndex(data.textures.empty() ? -1 : 0);
    if (data.textures.empty()) showTexture();
    m_uvEditor->setMeshes(data, -1, -1);
    m_uvTexture->setCurrentIndex(-1);
    m_uvTexture->setCurrentIndex(data.textures.empty() ? -1 : 0);
    showReduce();
    for (QComboBox* combo : { m_boneCombo, m_controllerCombo, m_attachmentCombo, m_hitboxCombo })
        if (combo->count()) combo->setCurrentIndex(0);
    showBone(m_boneCombo->currentIndex());
    showController(m_controllerCombo->currentIndex());
    showAttachment(m_attachmentCombo->currentIndex());
    showHitbox(m_hitboxCombo->currentIndex());
    fillRigBones();
    applyRigPaint();
}

void ModelViewerWindow::editModel(const QString& what, const QString& key, const std::function<void(StudioModel&)>& change)
{
    Asset* shown = asset();
    if (m_filling || !shown || !shown->undo) return;
    auto after = std::make_shared<StudioModel>(*shown->model);
    change(*after);
    shown->undo->push(new ModelEdit(this, shown->undo, what, key, shown->model, after));
}

void ModelViewerWindow::setModel(QUndoStack* stack, const std::shared_ptr<StudioModel>& model)
{
    for (size_t i = 0; i < m_assets.size(); ++i)
    {
        if (m_assets[i].undo != stack) continue;
        m_assets[i].model = model;
        if (static_cast<int>(i) == m_current)
        {
            m_view->replaceModel(0, model);
            refreshPanels();
        }
        return;
    }
}

void ModelViewerWindow::connectEdits()
{
    // edits keyed by part index; the same key merges steps
    auto onSequence = [this](const char* what, std::function<void(StudioSequence&)> change) {
        const int i = m_sequenceCombo->currentIndex();
        editModel(tr(what), QStringLiteral("sequence %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.sequences.size())) change(model.sequences[i]);
        });
    };
    auto onEvent = [this](const char* what, std::function<void(StudioEvent&)> change) {
        const int s = m_sequenceCombo->currentIndex(), e = m_eventCombo->currentIndex();
        editModel(tr(what), QStringLiteral("event %1 %2 %3").arg(s).arg(e).arg(QLatin1String(what)), [s, e, change](StudioModel& model) {
            if (s >= 0 && s < static_cast<int>(model.sequences.size()) && e >= 0 && e < static_cast<int>(model.sequences[s].events.size()))
                change(model.sequences[s].events[e]);
        });
    };
    auto onBone = [this](const char* what, std::function<void(StudioBone&)> change) {
        const int i = m_boneCombo->currentIndex();
        editModel(tr(what), QStringLiteral("bone %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.bones.size())) change(model.bones[i]);
        });
    };
    auto onController = [this](const char* what, std::function<void(StudioBoneController&)> change) {
        const int i = m_controllerCombo->currentIndex();
        editModel(tr(what), QStringLiteral("controller %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.controllers.size())) change(model.controllers[i]);
        });
    };
    auto onAttachment = [this](const char* what, std::function<void(StudioAttachment&)> change) {
        const int i = m_attachmentCombo->currentIndex();
        editModel(tr(what), QStringLiteral("attachment %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.attachments.size())) change(model.attachments[i]);
        });
    };
    auto onHitbox = [this](const char* what, std::function<void(StudioHitbox&)> change) {
        const int i = m_hitboxCombo->currentIndex();
        editModel(tr(what), QStringLiteral("hitbox %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.hitboxes.size())) change(model.hitboxes[i]);
        });
    };
    auto onTexture = [this](const char* what, std::function<void(StudioTexture&)> change) {
        const int i = m_textureCombo->currentIndex();
        editModel(tr(what), QStringLiteral("texture %1 %2").arg(i).arg(QLatin1String(what)), [i, change](StudioModel& model) {
            if (i >= 0 && i < static_cast<int>(model.textures.size())) change(model.textures[i]);
        });
    };
    auto onModel = [this](const char* what, std::function<void(StudioModel&)> change) { editModel(tr(what), QStringLiteral("model %1").arg(QLatin1String(what)), change); };
    auto onVector = [this](const VectorEdit& edit, std::function<void(const aiVector3D&)> apply) {
        for (QDoubleSpinBox* axis : edit.axis)
            connect(axis, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [&edit, apply]() { apply(edit.value()); });
    };

    connect(m_sequenceName, &QLineEdit::textEdited, this, [this, onSequence](const QString& text) {
        const QString problem = sequenceNameProblem(m_sequenceCombo->currentIndex(), text);
        m_sequenceName->setToolTip(problem);
        m_sequenceName->setStyleSheet(problem.isEmpty() ? QString() : QStringLiteral("QLineEdit { color: #d04040; }"));
        if (!problem.isEmpty()) return;
        const std::string name = text.toStdString();
        onSequence(QT_TR_NOOP("Sequence Name"), [name](StudioSequence& s) { s.name = name; });
    });
    connect(m_sequenceName, &QLineEdit::editingFinished, this, [this]() {
        const Asset* shown = asset();
        const int i = m_sequenceCombo->currentIndex();
        if (!shown || i < 0 || i >= static_cast<int>(shown->model->sequences.size())) return;
        m_sequenceName->setToolTip(QString());
        m_sequenceName->setStyleSheet(QString());
        showText(m_sequenceName, QString::fromStdString(shown->model->sequences[i].name));
    });
    connect(m_isLooping, &QCheckBox::toggled, this, [onSequence](bool on) {
        onSequence(QT_TR_NOOP("Is Looping"), [on](StudioSequence& s) { s.flags = on ? (s.flags | 1) : (s.flags & ~1); });
    });
    connect(m_sequenceFps, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [onSequence](double fps) {
        onSequence(QT_TR_NOOP("FPS"), [fps](StudioSequence& s) { s.fps = static_cast<float>(fps); });
    });
    connect(m_activity, QOverload<int>::of(&QSpinBox::valueChanged), this, [onSequence](int activity) {
        onSequence(QT_TR_NOOP("Activity"), [activity](StudioSequence& s) { s.activity = activity; });
    });
    connect(m_activityWeight, QOverload<int>::of(&QSpinBox::valueChanged), this, [onSequence](int weight) {
        onSequence(QT_TR_NOOP("Activity Weight"), [weight](StudioSequence& s) { s.activityWeight = weight; });
    });
    onVector(m_linearMovement, [onSequence](const aiVector3D& v) { onSequence(QT_TR_NOOP("Linear Movement"), [v](StudioSequence& s) { s.linearMovement = v; }); });
    connect(m_eventFrame, QOverload<int>::of(&QSpinBox::valueChanged), this, [onEvent](int frame) {
        onEvent(QT_TR_NOOP("Frame"), [frame](StudioEvent& e) { e.frame = frame; });
    });
    connect(m_eventId, QOverload<int>::of(&QSpinBox::valueChanged), this, [onEvent](int id) {
        onEvent(QT_TR_NOOP("Id"), [id](StudioEvent& e) { e.event = id; });
    });
    connect(m_eventOptions, &QLineEdit::textEdited, this, [onEvent](const QString& text) {
        onEvent(QT_TR_NOOP("Options"), [text](StudioEvent& e) { e.options = text.toStdString(); });
    });

    connect(m_subModelName, &QLineEdit::textEdited, this, [this](const QString& text) {
        const int part = m_partCombo->currentIndex(), sub = m_subModelCombo->currentIndex();
        editModel(tr("Name"), QStringLiteral("submodel %1 %2").arg(part).arg(sub), [part, sub, text](StudioModel& model) {
            if (part >= 0 && part < static_cast<int>(model.bodyParts.size()) && sub >= 0 && sub < static_cast<int>(model.bodyParts[part].models.size()))
                model.bodyParts[part].models[sub].name = text.toStdString();
        });
    });

    connect(m_textureName, &QLineEdit::textEdited, this, [onTexture](const QString& text) {
        onTexture(QT_TR_NOOP("Name"), [text](StudioTexture& t) { t.name = text.toStdString(); });
    });
    for (const auto& [box, flag] : m_textureFlags)
    {
        const int bit = flag;
        connect(box, &QCheckBox::toggled, this, [onTexture, bit](bool on) {
            onTexture(QT_TR_NOOP("Flags"), [on, bit](StudioTexture& t) { t.flags = on ? (t.flags | bit) : (t.flags & ~bit); });
        });
    }

    onVector(m_eyePosition, [onModel](const aiVector3D& v) { onModel(QT_TR_NOOP("Eye Position"), [v](StudioModel& m) { m.eyePosition = v; }); });
    onVector(m_boundsMin, [onModel](const aiVector3D& v) { onModel(QT_TR_NOOP("Bounding Box"), [v](StudioModel& m) { m.boundsMin = v; }); });
    onVector(m_boundsMax, [onModel](const aiVector3D& v) { onModel(QT_TR_NOOP("Bounding Box"), [v](StudioModel& m) { m.boundsMax = v; }); });
    onVector(m_clipMin, [onModel](const aiVector3D& v) { onModel(QT_TR_NOOP("Clipping Box"), [v](StudioModel& m) { m.clipMin = v; }); });
    onVector(m_clipMax, [onModel](const aiVector3D& v) { onModel(QT_TR_NOOP("Clipping Box"), [v](StudioModel& m) { m.clipMax = v; }); });
    for (const auto& [box, flag] : m_modelFlags)
    {
        const int bit = flag;
        connect(box, &QCheckBox::toggled, this, [onModel, bit](bool on) {
            onModel(QT_TR_NOOP("Flags"), [on, bit](StudioModel& m) { m.flags = on ? (m.flags | bit) : (m.flags & ~bit); });
        });
    }

    connect(m_boneName, &QLineEdit::textEdited, this, [onBone](const QString& text) {
        onBone(QT_TR_NOOP("Bone Name"), [text](StudioBone& b) { b.name = text.toStdString(); });
    });
    // value and scale: position     [0..2], angles [3..5]
    auto boneTriple = [onBone](const char* what, bool scale, int first) {
        return [onBone, what, scale, first](const aiVector3D& v) {
            onBone(what, [v, scale, first](StudioBone& b) {
                float* into = scale ? b.scale : b.value;
                into[first] = v.x;
                into[first + 1] = v.y;
                into[first + 2] = v.z;
            });
        };
    };
    onVector(m_bonePosition, boneTriple(QT_TR_NOOP("Position"), false, 0));
    onVector(m_bonePositionScale, boneTriple(QT_TR_NOOP("Position Scale"), true, 0));
    onVector(m_boneRotation, boneTriple(QT_TR_NOOP("Rotation"), false, 3));
    onVector(m_boneRotationScale, boneTriple(QT_TR_NOOP("Rotation Scale"), true, 3));

    connect(m_controllerStart, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [onController](double value) {
        onController(QT_TR_NOOP("Start"), [value](StudioBoneController& c) { c.start = static_cast<float>(value); });
    });
    connect(m_controllerEnd, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [onController](double value) {
        onController(QT_TR_NOOP("End"), [value](StudioBoneController& c) { c.end = static_cast<float>(value); });
    });
    connect(m_controllerBone, &QComboBox::currentIndexChanged, this, [onController](int bone) {
        if (bone >= 0) onController(QT_TR_NOOP("Bone"), [bone](StudioBoneController& c) { c.bone = bone; });
    });
    connect(m_controllerRest, QOverload<int>::of(&QSpinBox::valueChanged), this, [onController](int rest) {
        onController(QT_TR_NOOP("Rest"), [rest](StudioBoneController& c) { c.rest = rest; });
    });
    connect(m_controllerIndex, &QComboBox::currentIndexChanged, this, [onController](int index) {
        if (index >= 0) onController(QT_TR_NOOP("Index"), [index](StudioBoneController& c) { c.index = index; });
    });
    connect(m_controllerAxis, &QComboBox::currentIndexChanged, this, [onController](int axis) {
        // motion flags hold the axis plus the wrap flag
        if (axis >= 0) onController(QT_TR_NOOP("Axis"), [axis](StudioBoneController& c) { c.type = (c.type & ~0x3f) | (1 << axis); });
    });

    connect(m_attachmentName, &QLineEdit::textEdited, this, [onAttachment](const QString& text) {
        onAttachment(QT_TR_NOOP("Name"), [text](StudioAttachment& a) { a.name = text.toStdString(); });
    });
    connect(m_attachmentBone, &QComboBox::currentIndexChanged, this, [onAttachment](int bone) {
        if (bone >= 0) onAttachment(QT_TR_NOOP("Bone"), [bone](StudioAttachment& a) { a.bone = bone; });
    });
    onVector(m_attachmentOrigin, [onAttachment](const aiVector3D& v) { onAttachment(QT_TR_NOOP("Origin"), [v](StudioAttachment& a) { a.origin = v; }); });

    connect(m_hitboxBone, &QComboBox::currentIndexChanged, this, [onHitbox](int bone) {
        if (bone >= 0) onHitbox(QT_TR_NOOP("Bone"), [bone](StudioHitbox& h) { h.bone = bone; });
    });
    connect(m_hitboxGroup, QOverload<int>::of(&QSpinBox::valueChanged), this, [onHitbox](int group) {
        onHitbox(QT_TR_NOOP("Hitgroup"), [group](StudioHitbox& h) { h.group = group; });
    });
    onVector(m_hitboxMin, [onHitbox](const aiVector3D& v) { onHitbox(QT_TR_NOOP("Minimum"), [v](StudioHitbox& h) { h.min = v; }); });
    onVector(m_hitboxMax, [onHitbox](const aiVector3D& v) { onHitbox(QT_TR_NOOP("Maximum"), [v](StudioHitbox& h) { h.max = v; }); });
}

void ModelViewerWindow::refreshPanels()
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown) return;
    const StudioModel& data = *shown->model;
    // names may have been edited
    auto rename = [](QComboBox* combo, const std::function<QString(int)>& name) {
        const QSignalBlocker block(combo);
        for (int i = 0; i < combo->count(); ++i) combo->setItemText(i, name(i));
    };
    rename(m_sequenceCombo, [&](int i) { return indexed(data.sequences[i].name, i); });
    rename(m_textureCombo, [&](int i) { return textureLabel(data.textures[i]); });
    rename(m_uvTexture, [&](int i) { return textureLabel(data.textures[i]); });
    for (QComboBox* bones : { m_boneCombo, m_controllerBone, m_attachmentBone, m_hitboxBone })
        rename(bones, [&](int i) { return indexed(data.bones[i].name, i); });
    if (m_attachmentCombo->count() != static_cast<int>(data.attachments.size())) fillAttachments();
    rename(m_attachmentCombo, [&](int i) {
        return data.attachments[i].name.empty() ? tr("Attachment %1").arg(i + 1) : QString::fromStdString(data.attachments[i].name);
    });
    showModelData();
    const int event = m_eventCombo->currentIndex();
    fillSequence(m_sequenceCombo->currentIndex());
    if (event >= 0 && event < m_eventCombo->count())
    {
        {
            const QSignalBlocker block(m_eventCombo);
            m_eventCombo->setCurrentIndex(event);
        }
        showSequenceEvent(event);
    }
    showSubModel(m_subModelCombo->currentIndex());
    showTexture();
    showUvMap();
    rename(m_reduceTexture, [&](int i) { return i == 0 ? tr("All") : textureLabel(data.textures[i - 1]); });
    showReduce();
    showBone(m_boneCombo->currentIndex());
    showController(m_controllerCombo->currentIndex());
    showAttachment(m_attachmentCombo->currentIndex());
    showHitbox(m_hitboxCombo->currentIndex());
    // an edit may have moved vertices between bones
    fillRigBones();
    applyRigPaint();
}

void ModelViewerWindow::updateTabTitle(int index)
{
    if (index < 0 || index >= static_cast<int>(m_assets.size())) return;
    const Asset& tab = m_assets[index];
    // a star marks unsaved changes
    const QString title = QFileInfo(tab.path).fileName() + (tab.undo && !tab.undo->isClean() ? QStringLiteral("*") : QString());
    m_tabs->setTabText(index, title);
    m_tabs->setTabToolTip(index, QDir::toNativeSeparators(tab.path));
    if (index == m_current) setWindowTitle(title);
}

bool ModelViewerWindow::splitOversized()
{
    Asset* shown = asset();
    if (!shown) return false;
    const std::vector<StudioOversize> over = FindOversizedSubModels(*shown->model);
    if (over.empty()) return true;
    QStringList lines, kept;
    for (const StudioOversize& o : over)
    {
        const StudioBodyPart& part = shown->model->bodyParts[o.part];
        const QString line = tr("%1 / %2: %3 vertices, %4 normals")
                                 .arg(QString::fromStdString(part.name), QString::fromStdString(part.models[o.model].name))
                                 .arg(o.vertices)
                                 .arg(o.normals);
        (o.splittable ? lines : kept) << line;
    }
    QString text = tr("GoldSrc draws at most %1 vertices and %1 normals in a body part; more and the game draws it broken or not at all.")
                       .arg(kMaxStudioVertices);
    if (!lines.isEmpty())
        text += QStringLiteral("\n\n") + tr("These can be split into parts within the limit, which look the same:") + QStringLiteral("\n") + lines.join(QLatin1Char('\n'));
    if (!kept.isEmpty())
        text += QStringLiteral("\n\n") + tr("These are one of several choices of their part and cannot be split; reduce their polygons instead:") + QStringLiteral("\n") +
                kept.join(QLatin1Char('\n'));
    QMessageBox box(QMessageBox::Warning, tr("Body parts over the limit"), text, QMessageBox::NoButton, this);
    QPushButton* split = lines.isEmpty() ? nullptr : box.addButton(tr("Split and Save"), QMessageBox::AcceptRole);
    QPushButton* asIs = box.addButton(tr("Save As It Is"), QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(split ? split : asIs);
    box.exec();
    if (box.clickedButton() == asIs) return true;
    if (!split || box.clickedButton() != split) return false;

    auto parted = std::make_shared<StudioModel>(*shown->model);
    const SplitResult result = SplitOversizedSubModels(*parted);
    if (!result.error.empty())
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: %1").arg(QString::fromStdString(result.error)));
        QMessageBox::warning(this, tr("Body parts over the limit"), tr("The model cannot be split: it would need more than 32 body parts."));
        return false;
    }
    editModel(tr("Split Oversized Parts"), QString(), [&](StudioModel& model) { model = *parted; });
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Split %1 oversized submodel(s) into %2 more body part(s).").arg(result.split).arg(result.partsAdded));
    return true;
}

bool ModelViewerWindow::saveAs(const QString& path)
{
    // a part the engine cannot draw whole is offered a split first
    if (!splitOversized()) return false;
    Asset* shown = asset();
    if (!shown) return false;
    const QString whole = QFileInfo(path).absoluteFilePath();
    const int fileVersion = shown->model->fileVersion;
    if (fileVersion != 10 && whole == shown->path &&
        QMessageBox::question(this, tr("Save"), tr("%1 is a CSO model of version %2 and is saved as a GoldSrc model of version 10. Replace the file?").arg(QFileInfo(whole).fileName()).arg(fileVersion),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return false;
    // the textures of nameT.mdl are written too
    const std::filesystem::path target = FileIO::toPath(whole.toStdString());
    FileIO::keepOriginal(target);
    if (shown->model->externalTextures) FileIO::keepOriginal(target.parent_path() / (target.stem() += "T.mdl"));
    std::string error;
    if (!shown->model->Save(whole.toStdString(), error))
    {
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not save %1: %2").arg(QDir::toNativeSeparators(whole), QString::fromStdString(error)));
        QMessageBox::warning(this, tr("Save"), tr("Could not save %1.").arg(QFileInfo(whole).fileName()));
        return false;
    }
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Model saved: %1").arg(QDir::toNativeSeparators(whole)));
    shown->path = whole;
    shown->model->fileVersion = 10;
    if (shown->undo) shown->undo->setClean();
    updateTabTitle(m_current);
    return true;
}

void ModelViewerWindow::saveCurrent()
{
    if (const Asset* shown = asset()) saveAs(shown->path);
}

void ModelViewerWindow::saveCurrentAs()
{
    const Asset* shown = asset();
    if (!shown) return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Save As"), shown->path, tr("Studio models (*.mdl)"));
    if (!path.isEmpty()) saveAs(path);
}

bool ModelViewerWindow::confirmClose(int index)
{
    if (index < 0 || index >= static_cast<int>(m_assets.size()) || !m_assets[index].undo || m_assets[index].undo->isClean()) return true;
    // an SMD or QC model has nothing to save to
    if (m_assets[index].model->IsPreview()) return true;
    m_tabs->setCurrentIndex(index);
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, tr("Unsaved changes"), tr("%1 has changes that are not saved. Save them?").arg(QFileInfo(m_assets[index].path).fileName()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save) return saveAs(m_assets[index].path);
    return answer == QMessageBox::Discard;
}

bool ModelViewerWindow::closeAll()
{
    // with no model open there is nothing to warn about
    const Asset* shown = asset();
    if (shown && shown->model->attachments.size() > static_cast<size_t>(kStudioMaxAttachments))
    {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, tr("Warning"), tr("The model has more than %1 attachments. Maximum allowed is 4. Are you sure you want to continue?").arg(kStudioMaxAttachments),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (answer == QMessageBox::Cancel) return false;
    }
    for (int i = 0; i < static_cast<int>(m_assets.size()); ++i)
        if (!confirmClose(i)) return false;
    // discarded changes are not asked about again
    for (Asset& tab : m_assets)
        if (tab.undo) tab.undo->setClean();
    return true;
}

void ModelViewerWindow::closeEvent(QCloseEvent* event)
{
    if (!closeAll())
    {
        event->ignore();
        return;
    }
    // opened from Explorer, the program can end before this window is deleted
    saveLayout();
    QMainWindow::closeEvent(event);
}

void ModelViewerWindow::showModelData()
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown) return;
    const StudioModel& data = *shown->model;
    m_rootBones->setText(QString::number(std::count_if(data.bones.begin(), data.bones.end(), [](const StudioBone& bone) { return bone.parent < 0; })));
    m_eyePosition.set(data.eyePosition);
    m_boundsMin.set(data.boundsMin);
    m_boundsMax.set(data.boundsMax);
    m_clipMin.set(data.clipMin);
    m_clipMax.set(data.clipMax);
    for (const auto& [box, flag] : m_modelFlags) box->setChecked((data.flags & flag) != 0);

    // Dump Model Info text
    QString text = QStringLiteral("File: %1\n").arg(QDir::toNativeSeparators(shown->path));
    text += QStringLiteral("Bones: %1, sequences: %2, textures: %3, skins: %4\n").arg(data.bones.size()).arg(data.sequences.size()).arg(data.textures.size()).arg(data.skinFamilies.size());
    text += QStringLiteral("Attachments: %1, hitboxes: %2, bone controllers: %3\n").arg(data.attachments.size()).arg(data.hitboxes.size()).arg(data.controllers.size());
    auto vector = [](const aiVector3D& v) { return QStringLiteral("%1 %2 %3").arg(qcNumber(v.x), qcNumber(v.y), qcNumber(v.z)); };
    text += QStringLiteral("Eye position: %1\n").arg(vector(data.eyePosition));
    text += QStringLiteral("Bounding box: %1 to %2\n").arg(vector(data.boundsMin), vector(data.boundsMax));
    text += QStringLiteral("Clipping box: %1 to %2\n").arg(vector(data.clipMin), vector(data.clipMax));
    text += QStringLiteral("Flags: 0x%1\n").arg(data.flags, 0, 16);
    for (const StudioBodyPart& part : data.bodyParts)
    {
        text += QStringLiteral("Body part %1:\n").arg(QString::fromStdString(part.name));
        for (const StudioSubModel& sub : part.models)
        {
            int triangles = 0;
            for (const StudioMesh& mesh : sub.meshes) triangles += static_cast<int>(mesh.triangles.size()) / 3;
            text += QStringLiteral("    %1: %2 meshes, %3 vertices, %4 triangles\n").arg(QString::fromStdString(sub.name)).arg(sub.meshes.size()).arg(sub.vertices.size()).arg(triangles);
        }
    }
    for (size_t i = 0; i < data.sequences.size(); ++i)
        text += QStringLiteral("Sequence %1: %2, %3 frames at %4 fps\n").arg(i).arg(QString::fromStdString(data.sequences[i].name)).arg(data.sequences[i].frames).arg(data.sequences[i].fps);
    m_modelInfo = text;
}

void ModelViewerWindow::showSequence(int index)
{
    Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->sequences.size())) return;
    shown->sequence = index;
    m_view->setSequence(0, index);
    fillSequence(index);
    if (m_rigMode->currentIndex() == RigStretch) applyRigPaint();
}

void ModelViewerWindow::fillSequence(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->sequences.size())) return;
    const StudioSequence& sequence = shown->model->sequences[index];
    const int last = std::max(0, sequence.frames - 1);
    m_frameSlider->setRange(0, last * kFrameSteps);
    {
        const QSignalBlocker block(m_frameSpin);
        m_frameSpin->setRange(0.0, last);
    }
    m_blendCount->setText(QString::number(sequence.blends));
    m_duration->setText(QString::number(sequence.fps > 0.0f ? sequence.frames / sequence.fps : 0.0f, 'f', 2));
    m_frameCount->setText(QString::number(sequence.frames));
    m_blendSlider->setEnabled(sequence.blends > 1);
    m_blendSpin->setEnabled(sequence.blends > 1);
    {
        const QSignalBlocker block(m_blendSpin);
        m_blendSpin->setRange(std::min(sequence.blendStart, sequence.blendEnd), std::max(sequence.blendStart, sequence.blendEnd));
    }
    const float degrees = sequence.blendStart + (sequence.blendEnd - sequence.blendStart) * m_blendSlider->value() / kBlendSteps;
    {
        const QSignalBlocker block(m_blendSpin);
        m_blendSpin->setValue(degrees);
    }
    m_view->setAimPitch(0, degrees);
    if (!m_sequenceName->hasFocus() || m_sequenceName->styleSheet().isEmpty())
        showText(m_sequenceName, QString::fromStdString(sequence.name));
    m_isLooping->setChecked((sequence.flags & 1) != 0);
    m_sequenceFps->setValue(sequence.fps);
    m_activity->setValue(sequence.activity);
    m_activityWeight->setValue(sequence.activityWeight);
    m_linearMovement.set(sequence.linearMovement);
    {
        const QSignalBlocker block(m_eventCombo);
        m_eventCombo->clear();
        fillCombo(m_eventCombo, sequence.events, [this](size_t i) { return tr("Event %1").arg(i + 1); });
    }
    m_eventCombo->setCurrentIndex(sequence.events.empty() ? -1 : 0);
    showSequenceEvent(m_eventCombo->currentIndex());
}

QString ModelViewerWindow::sequenceNameProblem(int sequence, const QString& name)
{
    const Asset* shown = asset();
    if (!shown || sequence < 0 || sequence >= static_cast<int>(shown->model->sequences.size())) return tr("No sequence is selected.");
    if (name.isEmpty()) return tr("A sequence needs a name.");
    const std::vector<StudioSequence>& sequences = shown->model->sequences;
    for (size_t i = 0; i < sequences.size(); ++i)
    {
        if (static_cast<int>(i) != sequence && QString::fromStdString(sequences[i].name).compare(name, Qt::CaseInsensitive) == 0)
            return tr("Sequence %1 already has this name.").arg(i);
    }
    return QString();
}

void ModelViewerWindow::showSequenceEvent(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    const StudioEvent* event = nullptr;
    if (shown && shown->sequence >= 0 && shown->sequence < static_cast<int>(shown->model->sequences.size()))
    {
        const std::vector<StudioEvent>& events = shown->model->sequences[shown->sequence].events;
        if (index >= 0 && index < static_cast<int>(events.size())) event = &events[index];
    }
    m_eventFrame->setValue(event ? event->frame : 0);
    m_eventId->setValue(event ? event->event : 0);
    showText(m_eventOptions, event ? QString::fromStdString(event->options) : QString());
}

void ModelViewerWindow::showPart(int part)
{
    const Asset* shown = asset();
    {
        const QSignalBlocker block(m_subModelCombo);
        m_subModelCombo->clear();
        if (!shown || part < 0 || part >= static_cast<int>(shown->model->bodyParts.size())) return;
        const StudioBodyPart& body = shown->model->bodyParts[part];
        fillCombo(m_subModelCombo, body.models, [&](size_t i) { return tr("Submodel %1").arg(i + 1); });
        m_subModelCombo->setCurrentIndex(shown->body[part]);
    }
    showSubModel(shown->body[part]);
}

void ModelViewerWindow::showSubModel(int sub)
{
    const Filling filling(m_filling);
    Asset* shown = asset();
    const int part = m_partCombo->currentIndex();
    if (!shown || part < 0 || part >= static_cast<int>(shown->body.size())) return;
    const StudioBodyPart& body = shown->model->bodyParts[part];
    if (sub < 0 || sub >= static_cast<int>(body.models.size())) return;
    shown->body[part] = sub;
    m_view->setBody(0, part, sub);
    const StudioSubModel& model = body.models[sub];
    showText(m_subModelName, QString::fromStdString(model.name));
    m_meshCount->setText(QString::number(model.meshes.size()));
    m_vertexCount->setText(QString::number(model.vertices.size()));
    m_normalCount->setText(QString::number(model.normals.size()));
    // body value: each part's choice times the sizes of the parts before it
    int value = 0, base = 1;
    for (size_t i = 0; i < shown->body.size(); ++i)
    {
        value += shown->body[i] * base;
        base *= std::max<int>(1, static_cast<int>(shown->model->bodyParts[i].models.size()));
    }
    m_bodyValue->setText(QString::number(value));
    // the rig panel counts what is shown
    fillRigBones();
    applyRigPaint();
}

QImage ModelViewerWindow::textureView(int index, double scale, bool picture, bool lines, bool wrap, bool solid)
{
    const Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->textures.size())) return QImage();
    const StudioTexture& texture = shown->model->textures[index];
    QImage image = StudioModelView::textureImage(texture, m_topSpin->value(), m_bottomSpin->value());
    if (image.isNull()) return image;
    const QSize size(static_cast<int>(texture.width * scale), static_cast<int>(texture.height * scale));
    image = picture ? image.scaled(size, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_ARGB32) : QImage(size, QImage::Format_ARGB32);
    if (!picture) image.fill(Qt::black);
    if (!lines) return image;
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, !solid && m_smoothUv->isChecked());
    painter.setPen(QPen(solid ? QColor(255, 255, 255) : QColor(255, 255, 255, 200), 0));
    painter.setBrush(Qt::NoBrush);
    // first mesh item = all meshes of the texture
    const int onlyMesh = m_meshCombo->currentIndex() - 1;
    int meshNumber = -1;
    for (const StudioBodyPart& part : shown->model->bodyParts)
        for (const StudioSubModel& sub : part.models)
            for (const StudioMesh& mesh : sub.meshes)
            {
                if (mesh.texture != index) continue;
                ++meshNumber;
                if (onlyMesh >= 0 && meshNumber != onlyMesh) continue;
                for (size_t i = 0; i + 2 < mesh.triangles.size(); i += 3)
                {
                    QPointF corner[3];
                    double low[2] = { 1e9, 1e9 }, high[2] = { -1e9, -1e9 };
                    for (int k = 0; k < 3; ++k)
                    {
                        const StudioTriVertex& at = mesh.triangles[i + k];
                        corner[k] = QPointF(at.u * size.width(), at.v * size.height());
                        low[0] = std::min<double>(low[0], at.u), high[0] = std::max<double>(high[0], at.u);
                        low[1] = std::min<double>(low[1], at.v), high[1] = std::max<double>(high[1], at.v);
                    }
                    // a copy for every texture tile the triangle crosses, moved onto this one
                    const int fromU = wrap ? static_cast<int>(std::floor(low[0])) : 0, toU = wrap ? static_cast<int>(std::ceil(high[0])) - 1 : 0;
                    const int fromV = wrap ? static_cast<int>(std::floor(low[1])) : 0, toV = wrap ? static_cast<int>(std::ceil(high[1])) - 1 : 0;
                    if (toU - fromU > 64 || toV - fromV > 64) continue;
                    for (int tileU = fromU; tileU <= std::max(fromU, toU); ++tileU)
                        for (int tileV = fromV; tileV <= std::max(fromV, toV); ++tileV)
                        {
                            const QPointF shift(-tileU * size.width(), -tileV * size.height());
                            const QPointF moved[3] = { corner[0] + shift, corner[1] + shift, corner[2] + shift };
                            painter.drawPolygon(moved, 3);
                        }
                }
            }
    return image;
}

void ModelViewerWindow::showTexture()
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    const int index = m_textureCombo->currentIndex();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->textures.size()))
    {
        m_textureName->clear();
        for (const auto& [box, flag] : m_textureFlags) box->setChecked(false);
        return;
    }
    const StudioTexture& texture = shown->model->textures[index];
    showText(m_textureName, QString::fromStdString(texture.name));
    for (const auto& [box, flag] : m_textureFlags) box->setChecked((texture.flags & flag) != 0);
    // UV map alone is drawn on black
    const bool lines = m_showUv->isChecked();
    const QImage image = textureView(index, m_scaleSpin->value(), !lines || m_overlayUv->isChecked(), lines);
    if (!image.isNull()) m_textureImage->setPixmap(QPixmap::fromImage(image));
}

void ModelViewerWindow::showBone(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->bones.size()))
    {
        m_boneName->clear();
        m_parentBone->clear();
        return;
    }
    const StudioBone& bone = shown->model->bones[index];
    showText(m_boneName, QString::fromStdString(bone.name));
    m_parentBone->setText(bone.parent >= 0 ? indexed(shown->model->bones[bone.parent].name, bone.parent) : tr("None (-1)"));
    m_bonePosition.set(aiVector3D(bone.value[0], bone.value[1], bone.value[2]));
    m_bonePositionScale.set(aiVector3D(bone.scale[0], bone.scale[1], bone.scale[2]));
    m_boneRotation.set(aiVector3D(bone.value[3], bone.value[4], bone.value[5]));
    m_boneRotationScale.set(aiVector3D(bone.scale[3], bone.scale[4], bone.scale[5]));
    applyHighlight();
}

void ModelViewerWindow::showController(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->controllers.size())) return;
    const StudioBoneController& picked = shown->model->controllers[index];
    m_controllerStart->setValue(picked.start);
    m_controllerEnd->setValue(picked.end);
    m_controllerBone->setCurrentIndex(picked.bone);
    m_controllerRest->setValue(picked.rest);
    m_controllerIndex->setCurrentIndex(std::clamp(picked.index, 0, m_controllerIndex->count() - 1));
    // motion flag bit = axis
    int axis = 0;
    while (axis < 5 && !(picked.type & (1 << axis))) ++axis;
    m_controllerAxis->setCurrentIndex(axis);
    {
        const QSignalBlocker block(m_controllerSpin);
        m_controllerSpin->setRange(std::min(picked.start, picked.end), std::max(picked.start, picked.end));
    }
    setControllerValue(shown->controllers[index]);
}

void ModelViewerWindow::setControllerValue(float value)
{
    Asset* shown = asset();
    const int index = m_controllerCombo->currentIndex();
    if (!shown || index < 0 || index >= static_cast<int>(shown->controllers.size())) return;
    const StudioBoneController& picked = shown->model->controllers[index];
    // all mouth controllers share one value
    for (size_t i = 0; i < shown->controllers.size(); ++i)
        if (static_cast<int>(i) == index || (picked.index == 4 && shown->model->controllers[i].index == 4)) shown->controllers[i] = value;
    m_view->setControllers(0, shown->controllers);
    const float reach = picked.end - picked.start;
    const QSignalBlocker blockSlider(m_controllerSlider), blockSpin(m_controllerSpin);
    m_controllerSlider->setValue(reach != 0.0f ? std::clamp(static_cast<int>(std::lround((value - picked.start) / reach * kControllerSteps)), 0, kControllerSteps) : 0);
    m_controllerSpin->setValue(value);
}

void ModelViewerWindow::showAttachment(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    const int count = shown ? static_cast<int>(shown->model->attachments.size()) : 0;
    m_attachmentLimit->setText(tr("GoldSrc supports at most %1 attachments; this model has %2. Please decrease to 4 attachments. otherwise the engine will crash.").arg(kStudioMaxAttachments).arg(count));
    m_attachmentLimit->setVisible(count > kStudioMaxAttachments);
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->attachments.size()))
    {
        m_attachmentName->clear();
        m_attachmentQc->clear();
        return;
    }
    const StudioAttachment& attachment = shown->model->attachments[index];
    showText(m_attachmentName, QString::fromStdString(attachment.name));
    m_attachmentBone->setCurrentIndex(attachment.bone);
    m_attachmentOrigin.set(attachment.origin);
    const QString bone = QString::fromStdString(shown->model->bones[std::clamp(attachment.bone, 0, static_cast<int>(shown->model->bones.size()) - 1)].name);
    m_attachmentQc->setText(QStringLiteral("$attachment %1 \"%2\" %3 %4 %5").arg(index).arg(bone, qcNumber(attachment.origin.x), qcNumber(attachment.origin.y), qcNumber(attachment.origin.z)));
    applyHighlight();
}

void ModelViewerWindow::fillAttachments()
{
    const Asset* shown = asset();
    if (!shown) return;
    const StudioModel& data = *shown->model;
    const int was = m_attachmentCombo->currentIndex();
    const QSignalBlocker block(m_attachmentCombo);
    m_attachmentCombo->clear();
    fillCombo(m_attachmentCombo, data.attachments, [&](size_t i) {
        return data.attachments[i].name.empty() ? tr("Attachment %1").arg(i + 1) : QString::fromStdString(data.attachments[i].name);
    });
    m_attachmentCombo->setCurrentIndex(std::min(std::max(was, 0), m_attachmentCombo->count() - 1));
}

void ModelViewerWindow::showHitbox(int index)
{
    const Filling filling(m_filling);
    const Asset* shown = asset();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->hitboxes.size()))
    {
        m_hitboxQc->clear();
        return;
    }
    const StudioHitbox& hitbox = shown->model->hitboxes[index];
    m_hitboxBone->setCurrentIndex(hitbox.bone);
    m_hitboxGroup->setValue(hitbox.group);
    m_hitboxMin.set(hitbox.min);
    m_hitboxMax.set(hitbox.max);
    const QString bone = QString::fromStdString(shown->model->bones[std::clamp(hitbox.bone, 0, static_cast<int>(shown->model->bones.size()) - 1)].name);
    m_hitboxQc->setText(QStringLiteral("$hbox %1 \"%2\" %3 %4 %5 %6 %7 %8")
                            .arg(hitbox.group)
                            .arg(bone, qcNumber(hitbox.min.x), qcNumber(hitbox.min.y), qcNumber(hitbox.min.z), qcNumber(hitbox.max.x), qcNumber(hitbox.max.y), qcNumber(hitbox.max.z)));
    applyHighlight();
}

void ModelViewerWindow::applyHighlight()
{
    m_view->setHighlight(m_highlightBone->isChecked() ? m_boneCombo->currentIndex() : -1,
                         m_highlightAttachment->isChecked() ? m_attachmentCombo->currentIndex() : -1,
                         m_highlightHitbox->isChecked() ? m_hitboxCombo->currentIndex() : -1);
}

void ModelViewerWindow::applyDisplay()
{
    StudioModelView::Display display;
    // list order is the reverse of the view's modes
    display.mode = StudioModelView::Display::Wireframe - m_modeCombo->currentIndex();
    display.opacity = m_opacitySlider->value() / 100.0f;
    for (const auto& [check, member] : m_displayChecks) display.*member = check->isChecked();
    display.ground = m_showGround->isChecked();
    display.aspectWidth = m_aspectWidth->value();
    display.aspectHeight = m_aspectHeight->value();
    m_view->setDisplay(display);
}

void ModelViewerWindow::applyPlacement()
{
    const aiVector3D place = m_origin.value();
    aiMatrix4x4 placement;
    placement.a4 = place.x;
    placement.b4 = place.y;
    placement.c4 = place.z;
    m_view->setPlacement(0, placement);
}

void ModelViewerWindow::applyCamera()
{
    const int camera = std::clamp(m_cameraCombo->currentIndex(), 0, 2);
    m_cameraStack->setCurrentIndex(camera);
    m_view->setCamera(kCameras[camera]);
    m_view->setFieldOfView(static_cast<float>(m_fovSpins[camera]->value()));
    m_view->setOrthographic(camera == 0 && m_projectionCombo->currentIndex() == 1);
}

void ModelViewerWindow::applyCameraPlace()
{
    StudioModelView::ViewPlace place = m_view->viewPlace();
    const int camera = m_cameraCombo->currentIndex();
    if (camera == 1) return;
    const int which = camera == 0 ? 0 : 1;
    place.pitch = static_cast<float>(m_pitchSpins[which]->value());
    place.yaw = static_cast<float>(m_yawSpins[which]->value());
    if (camera == 0)
    {
        const aiVector3D center = m_cameraCenter.value();
        place.target = QVector3D(center.x, center.y, center.z);
        place.distance = static_cast<float>(m_distanceSpin->value());
    }
    else
    {
        const aiVector3D eye = m_freeOrigin.value();
        place.freeEye = QVector3D(eye.x, eye.y, eye.z);
    }
    m_view->setViewPlace(place);
}

void ModelViewerWindow::copyCamera()
{
    const StudioModelView::ViewPlace place = m_view->viewPlace();
    const int camera = std::clamp(m_cameraCombo->currentIndex(), 0, 2);
    QStringList values{ QStringLiteral("VortigauntCamera"), QString::number(camera), QString::number(m_fovSpins[camera]->value()), QString::number(m_projectionCombo->currentIndex()) };
    for (float value : { place.target.x(), place.target.y(), place.target.z(), place.freeEye.x(), place.freeEye.y(), place.freeEye.z(), place.distance, place.yaw, place.pitch })
        values << QString::number(value, 'g', 9);
    QApplication::clipboard()->setText(values.join(QLatin1Char(' ')));
}

bool ModelViewerWindow::pasteCamera()
{
    const QStringList values = QApplication::clipboard()->text().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (values.size() != 13 || values[0] != QLatin1String("VortigauntCamera")) return false;
    float numbers[12];
    for (int i = 0; i < 12; ++i)
    {
        bool ok = false;
        numbers[i] = values[i + 1].toFloat(&ok);
        if (!ok || !std::isfinite(numbers[i])) return false;
    }
    const int camera = std::clamp(static_cast<int>(numbers[0]), 0, 2);
    m_cameraCombo->setCurrentIndex(camera);
    m_fovSpins[camera]->setValue(numbers[1]);
    m_projectionCombo->setCurrentIndex(std::clamp(static_cast<int>(numbers[2]), 0, 1));
    StudioModelView::ViewPlace place;
    place.target = QVector3D(numbers[3], numbers[4], numbers[5]);
    place.freeEye = QVector3D(numbers[6], numbers[7], numbers[8]);
    place.distance = numbers[9];
    place.yaw = numbers[10];
    place.pitch = numbers[11];
    m_view->setViewPlace(place);
    refresh();
    return true;
}

void ModelViewerWindow::stepFrames(int frames)
{
    m_playButton->setChecked(false);
    m_view->setFramePosition(static_cast<float>(std::max(0, m_view->frame() + frames)));
    refresh();
}

void ModelViewerWindow::centerOn(float yaw, float pitch)
{
    m_cameraCombo->setCurrentIndex(0);
    m_view->setCameraAngles(yaw, pitch);
    m_view->fitView();
}

void ModelViewerWindow::refresh()
{
    if (!m_view->isVisible() && !testAttribute(Qt::WA_DontShowOnScreen)) return;
    playEvents();
    moveMouth();
    const float position = m_view->framePosition();
    if (!m_frameSlider->isSliderDown())
    {
        const QSignalBlocker block(m_frameSlider);
        m_frameSlider->setValue(static_cast<int>(std::lround(position * kFrameSteps)));
    }
    if (!m_frameSpin->hasFocus())
    {
        const QSignalBlocker block(m_frameSpin);
        m_frameSpin->setValue(position);
    }
    // update counts once a second
    if (++m_refreshTicks % (1000 / kRefreshMs) == 0)
    {
        m_fpsLabel->setText(QString::number(m_view->framesPerSecond(), 'f', 0));
        m_polygonsLabel->setText(QString::number(m_view->drawnTriangles()));
    }

    // camera fields follow the mouse unless being edited
    const QWidget* focus = QApplication::focusWidget();
    if (focus && m_cameraStack->isAncestorOf(focus)) return;
    const StudioModelView::ViewPlace place = m_view->viewPlace();
    for (int which = 0; which < 2; ++which)
    {
        const QSignalBlocker blockPitch(m_pitchSpins[which]), blockYaw(m_yawSpins[which]);
        m_pitchSpins[which]->setValue(place.pitch);
        m_yawSpins[which]->setValue(std::fmod(std::fmod(place.yaw, 360.0f) + 360.0f, 360.0f));
    }
    m_cameraCenter.set(aiVector3D(place.target.x(), place.target.y(), place.target.z()));
    m_freeOrigin.set(aiVector3D(place.freeEye.x(), place.freeEye.y(), place.freeEye.z()));
    const QSignalBlocker blockDistance(m_distanceSpin);
    m_distanceSpin->setValue(place.distance);
}

void ModelViewerWindow::openFiles()
{
    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Open a model"), QString(), tr("Studio models (*.mdl *.qc *.smd);;All files (*.*)"));
    openPaths(paths, false);
}

void ModelViewerWindow::saveScreenshot()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Save screenshot"), QString(), tr("Images (*.png *.jpg *.bmp)"));
    if (path.isEmpty()) return;
    if (!m_view->grabFramebuffer().save(path)) VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not write %1").arg(QDir::toNativeSeparators(path)));
}

void ModelViewerWindow::dumpInfo()
{
    const Asset* shown = asset();
    if (!shown) return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Save model info"), QFileInfo(shown->path).completeBaseName() + QStringLiteral(".txt"), tr("Text files (*.txt)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(m_modelInfo.toUtf8());
    else
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not write %1").arg(QDir::toNativeSeparators(path)));
}

void ModelViewerWindow::exportTexture()
{
    const Asset* shown = asset();
    const int index = m_textureCombo->currentIndex();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->textures.size())) return;
    const StudioTexture& texture = shown->model->textures[index];
    const QString path = QFileDialog::getSaveFileName(this, tr("Export the texture"), QString::fromStdString(texture.name), tr("Images (*.bmp *.png)"));
    if (path.isEmpty()) return;
    if (!StudioModelView::textureImage(texture).convertToFormat(QImage::Format_RGB32).save(path))
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not write %1").arg(QDir::toNativeSeparators(path)));
}

void ModelViewerWindow::exportUvMap()
{
    const Asset* shown = asset();
    const int index = m_textureCombo->currentIndex();
    if (!shown || index < 0 || index >= static_cast<int>(shown->model->textures.size())) return;
    const QString name = QFileInfo(QString::fromStdString(shown->model->textures[index].name)).completeBaseName() + QStringLiteral("_uv.png");
    QDialog options(this);
    options.setWindowTitle(tr("Export UV Map"));
    auto* form = new QFormLayout(&options);
    auto* scale = new QSpinBox();
    scale->setRange(1, 8);
    scale->setSuffix(QStringLiteral("x"));
    form->addRow(tr("Size"), scale);
    auto* wrap = new QCheckBox(tr("Wrap UVs outside the texture back inside"));
    wrap->setToolTip(tr("Parts mapped past the texture's edge are drawn where the game shows them, as the texture repeats"));
    wrap->setChecked(true);
    form->addRow(wrap);
    auto* picture = new QCheckBox(tr("Draw the texture under the lines"));
    form->addRow(picture);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &options, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &options, &QDialog::reject);
    if (options.exec() != QDialog::Accepted) return;
    const QString path = QFileDialog::getSaveFileName(this, tr("Export UV Map"), name, tr("Images (*.png *.bmp)"));
    if (path.isEmpty()) return;
    if (!textureView(index, scale->value(), picture->isChecked(), true, wrap->isChecked(), true).save(path))
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("ERROR: Could not write %1").arg(QDir::toNativeSeparators(path)));
}

void ModelViewerWindow::exportAllTextures()
{
    const Asset* shown = asset();
    if (!shown) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Export the textures to"));
    if (folder.isEmpty()) return;
    int written = 0;
    for (const StudioTexture& texture : shown->model->textures)
        if (StudioModelView::textureImage(texture).convertToFormat(QImage::Format_RGB32).save(QDir(folder).filePath(QFileInfo(QString::fromStdString(texture.name)).completeBaseName() + QStringLiteral(".bmp"))))
            ++written;
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1 textures exported to %2").arg(written).arg(QDir::toNativeSeparators(folder)));
}
