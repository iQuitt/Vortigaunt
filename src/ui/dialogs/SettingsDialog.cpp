// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "SettingsDialog.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QLabel>
#include <QFileDialog>
#include <QPushButton>
#include <QMessageBox>
#include <QProcess>
#include <QApplication>
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QStandardPaths>
#include <QFile>
#include <QLibrary>
#include <QDesktopServices>
#include <QUrl>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "LanguageManager.h"
#include "ShellActionDialog.h"
#include "core/VortigauntLog.h"
#include "core/plugins/PluginManager.h"

static const QString SETTINGS_ORG = "Vortigaunt";
static const QString SETTINGS_APP = "VortigauntTool";
static const QString KEY_MODEL_VIEWER = "GoldSrc/ModelViewerPath";
static const QString KEY_STUDIOMDL = "GoldSrc/StudioMdlPath";
static const QString KEY_OWN_STUDIOMDL = "GoldSrc/UseOwnStudioMdl";
static const QString KEY_DEVELOPER_MODE = "General/DeveloperMode";
static const QString KEY_MIRROR_UV_Y = "Models/MirrorUVY";
static const QString KEY_DISCORD_RPC = "General/DiscordRPC";
static const QString KEY_EXTRACT_PATH = "General/ExtractPath";
static const QString KEY_DARK_THEME = "General/DarkTheme";  // no longer read: the theme is always dark

// one line per loaded plugin with the formats it reads, then the plugins that failed and why
static QString pluginStatusHtml()
{
    PluginManager& manager = PluginManager::Instance();
    if (manager.Plugins().empty() && manager.Failures().empty())
        return SettingsDialog::tr("No plugins installed. A plugin goes in its own folder: plugins/&lt;name&gt;/&lt;name&gt;.dll");
    QStringList lines;
    for (const LoadedPlugin& loaded : manager.Plugins())
    {
        const VtPlugin* plugin = loaded.plugin;
        QStringList extensions;
        for (int32_t i = 0; i < plugin->modelFormatCount; ++i)
            extensions << QString::fromUtf8(plugin->modelFormats[i]->extensions).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        QString line = QStringLiteral("<span style=\"color:#3cb371\">%1</span> <b>%2</b>").arg(SettingsDialog::tr("Loaded:"), QString::fromUtf8(plugin->name).toHtmlEscaped());
        if (plugin->version) line += QLatin1Char(' ') + QString::fromUtf8(plugin->version).toHtmlEscaped();
        if (!extensions.isEmpty()) line += QStringLiteral(" (%1)").arg(extensions.join(QLatin1Char(' ')).toHtmlEscaped());
        lines << line;
    }
    for (const PluginLoadFailure& failure : manager.Failures())
        lines << QStringLiteral("<span style=\"color:#e05050\">%1</span> %2: %3")
                     .arg(SettingsDialog::tr("Not loaded:"), QFileInfo(QString::fromStdString(failure.path)).fileName().toHtmlEscaped(),
                          QString::fromStdString(failure.reason).toHtmlEscaped());
    return lines.join(QStringLiteral("<br>"));
}

SettingsDialog::SettingsDialog(QWidget* parent)
    : QDialog(parent)
{
    setupUI();
    loadSettings();
}

void SettingsDialog::setupUI()
{
    setWindowTitle(tr("Settings"));
    resize(500, 200);

    auto* mainLayout = new QVBoxLayout(this);

    auto* viewersGroup = new QGroupBox(tr("Model Compiler (Half-Life)"));
    auto* viewersLayout = new QVBoxLayout();

    // Model compiler: Vortigaunt's own studiomdl unless the user ticks theirs
    m_ownStudioMdlCheck = new QCheckBox(tr("Use my own studiomdl instead of Vortigaunt's"));
    m_ownStudioMdlCheck->setToolTip(tr("Vortigaunt comes with its own studiomdl, which reads PNG and TGA textures, splits parts over the vertex limit and "
                                       "tells the file and line of an error. Tick this to compile with another one."));
    viewersLayout->addWidget(m_ownStudioMdlCheck);
    auto* compilerLayout = new QHBoxLayout();
    compilerLayout->addWidget(new QLabel(tr("Model Compiler:")));
    m_studioMdlEdit = new QLineEdit();
    m_studioMdlEdit->setPlaceholderText(tr("Path your Model Compiler..."));
    m_browseStudioMdlButton = new QPushButton(tr("Browse..."));
    compilerLayout->addWidget(m_studioMdlEdit, 1);
    compilerLayout->addWidget(m_browseStudioMdlButton);
    viewersLayout->addLayout(compilerLayout);
    connect(m_ownStudioMdlCheck, &QCheckBox::toggled, this, [this](bool own) {
        m_studioMdlEdit->setEnabled(own);
        m_browseStudioMdlButton->setEnabled(own);
    });

    viewersGroup->setLayout(viewersLayout);

    // Paths Group
    auto* pathsGroup = new QGroupBox(tr("Paths"));
    auto* pathsLayout = new QVBoxLayout();

    auto* extractLayout = new QHBoxLayout();
    extractLayout->addWidget(new QLabel(tr("Default Extract Path:")));
    m_extractPathEdit = new QLineEdit();
    m_extractPathEdit->setPlaceholderText(tr("Leave empty for Desktop..."));
    m_browseExtractPathButton = new QPushButton(tr("Browse..."));
    extractLayout->addWidget(m_extractPathEdit, 1);
    extractLayout->addWidget(m_browseExtractPathButton);
    pathsLayout->addLayout(extractLayout);

    pathsGroup->setLayout(pathsLayout);

    // General Settings Group
    auto* generalGroup = new QGroupBox(tr("General"));
    auto* generalLayout = new QVBoxLayout();
    
    m_developerModeCheck = new QCheckBox(tr("Enable Developer Mode"));
    generalLayout->addWidget(m_developerModeCheck);

	m_discordRpcCheck = new QCheckBox(tr("Enable Discord Rich Presence"));
	generalLayout->addWidget(m_discordRpcCheck);


    generalGroup->setLayout(generalLayout);

    // which plugins are installed, and why one did not load
    auto* pluginsGroup = new QGroupBox(tr("Plugins"));
    auto* pluginsLayout = new QVBoxLayout();
    auto* pluginsLabel = new QLabel(pluginStatusHtml());
    pluginsLabel->setTextFormat(Qt::RichText);
    pluginsLabel->setWordWrap(true);
    pluginsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    pluginsLayout->addWidget(pluginsLabel);
    const QString pluginFolder = QString::fromStdString(PluginManager::Folder());
    auto* pluginFolderLayout = new QHBoxLayout();
    auto* pluginFolderLabel = new QLabel(tr("Folder: %1").arg(QDir::toNativeSeparators(pluginFolder)));
    pluginFolderLabel->setWordWrap(true);
    pluginFolderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* openPluginFolderButton = new QPushButton(tr("Open Folder"));
    openPluginFolderButton->setEnabled(!pluginFolder.isEmpty());
    pluginFolderLayout->addWidget(pluginFolderLabel, 1);
    pluginFolderLayout->addWidget(openPluginFolderButton);
    pluginsLayout->addLayout(pluginFolderLayout);
    pluginsGroup->setLayout(pluginsLayout);
    connect(openPluginFolderButton, &QPushButton::clicked, this, [pluginFolder]() {
        QDir().mkpath(pluginFolder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(pluginFolder));
    });

    // Buttons
    auto* buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();
    auto* saveButton = new QPushButton(tr("Save"));
    auto* cancelButton = new QPushButton(tr("Cancel"));
    buttonLayout->addWidget(saveButton);
    buttonLayout->addWidget(cancelButton);

    mainLayout->addWidget(viewersGroup);
    mainLayout->addWidget(pathsGroup);
    mainLayout->addWidget(generalGroup);
    mainLayout->addWidget(pluginsGroup);
#ifdef Q_OS_WIN
    auto* shellGroup = new QGroupBox(tr("Shells"));
    auto* shellLayout = new QVBoxLayout();

    m_thumbnailerStatusLabel = new QLabel();
    shellLayout->addWidget(m_thumbnailerStatusLabel);

    auto* shellButtonsLayout = new QHBoxLayout();
    m_registerThumbnailerBtn = new QPushButton(tr("Register DTX Thumbnailer"));
    m_unregisterThumbnailerBtn = new QPushButton(tr("Unregister DTX Thumbnailer"));
    shellButtonsLayout->addWidget(m_registerThumbnailerBtn);
    shellButtonsLayout->addWidget(m_unregisterThumbnailerBtn);
    shellLayout->addLayout(shellButtonsLayout);

    m_vtfThumbnailerStatusLabel = new QLabel();
    shellLayout->addWidget(m_vtfThumbnailerStatusLabel);

    auto* vtfShellButtonsLayout = new QHBoxLayout();
    m_registerVtfThumbnailerBtn = new QPushButton(tr("Register VTF Thumbnailer"));
    m_unregisterVtfThumbnailerBtn = new QPushButton(tr("Unregister VTF Thumbnailer"));
    vtfShellButtonsLayout->addWidget(m_registerVtfThumbnailerBtn);
    vtfShellButtonsLayout->addWidget(m_unregisterVtfThumbnailerBtn);
    shellLayout->addLayout(vtfShellButtonsLayout);

    m_mdlThumbnailerStatusLabel = new QLabel();
    shellLayout->addWidget(m_mdlThumbnailerStatusLabel);

    auto* mdlShellButtonsLayout = new QHBoxLayout();
    m_registerMdlThumbnailerBtn = new QPushButton(tr("Register MDL Thumbnailer"));
    m_unregisterMdlThumbnailerBtn = new QPushButton(tr("Unregister MDL Thumbnailer"));
    mdlShellButtonsLayout->addWidget(m_registerMdlThumbnailerBtn);
    mdlShellButtonsLayout->addWidget(m_unregisterMdlThumbnailerBtn);
    shellLayout->addLayout(mdlShellButtonsLayout);

    m_contextMenuStatusLabel = new QLabel();
    shellLayout->addWidget(m_contextMenuStatusLabel);

    auto* contextMenuButtonsLayout = new QHBoxLayout();
    m_registerContextMenuBtn = new QPushButton(tr("Register Context Menu"));
    m_registerContextMenuBtn->setToolTip(tr("Adds a VortigauntTool submenu to .mdl, .qc, .fbx and .glb files in Explorer"));
    m_unregisterContextMenuBtn = new QPushButton(tr("Unregister Context Menu"));
    contextMenuButtonsLayout->addWidget(m_registerContextMenuBtn);
    contextMenuButtonsLayout->addWidget(m_unregisterContextMenuBtn);
    shellLayout->addLayout(contextMenuButtonsLayout);

    shellGroup->setLayout(shellLayout);
    mainLayout->addWidget(shellGroup);
#endif
    mainLayout->addStretch();
    mainLayout->addLayout(buttonLayout);

    // Connections
    connect(m_browseStudioMdlButton, &QPushButton::clicked, this, &SettingsDialog::onBrowseStudioMdl);
    connect(m_browseExtractPathButton, &QPushButton::clicked, this, &SettingsDialog::onBrowseExtractPath);
    connect(saveButton, &QPushButton::clicked, this, &SettingsDialog::onSave);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
#ifdef Q_OS_WIN
    connect(m_registerThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onRegisterThumbnailer);
    connect(m_unregisterThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onUnregisterThumbnailer);
    connect(m_registerVtfThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onRegisterVtfThumbnailer);
    connect(m_unregisterVtfThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onUnregisterVtfThumbnailer);
    connect(m_registerMdlThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onRegisterMdlThumbnailer);
    connect(m_unregisterMdlThumbnailerBtn, &QPushButton::clicked, this, &SettingsDialog::onUnregisterMdlThumbnailer);
    connect(m_registerContextMenuBtn, &QPushButton::clicked, this, &SettingsDialog::onRegisterContextMenu);
    connect(m_unregisterContextMenuBtn, &QPushButton::clicked, this, &SettingsDialog::onUnregisterContextMenu);
#endif
}

void SettingsDialog::loadSettings()
{
    m_studioMdlEdit->setText(QDir::toNativeSeparators(getOwnStudioMdlPath()));
    m_ownStudioMdlCheck->setChecked(getUseOwnStudioMdl());
    m_studioMdlEdit->setEnabled(m_ownStudioMdlCheck->isChecked());
    m_browseStudioMdlButton->setEnabled(m_ownStudioMdlCheck->isChecked());
    m_extractPathEdit->setText(getDefaultExtractPath());
    m_developerModeCheck->setChecked(getDeveloperMode());
	m_discordRpcCheck->setChecked(getDiscordRpcMode());
#ifdef Q_OS_WIN
    updateThumbnailerStatus();
    updateVtfThumbnailerStatus();
    updateMdlThumbnailerStatus();
    updateContextMenuStatus();
#endif
}

void SettingsDialog::onBrowseStudioMdl()
{
    QString path = QFileDialog::getOpenFileName(
        this,
        tr("Select studiomdl Executable"),
        m_studioMdlEdit->text(),
        tr("Executables (*.exe);;All files (*.*)")
    );

    if (!path.isEmpty())
        m_studioMdlEdit->setText(path);
}

void SettingsDialog::onBrowseExtractPath()
{
    QString path = QFileDialog::getExistingDirectory(
        this,
        tr("Select Default Extract Directory"),
        m_extractPathEdit->text()
    );

    if (!path.isEmpty())
        m_extractPathEdit->setText(path);
}

void SettingsDialog::onSave()
{
    {
        QSettings settings(SETTINGS_ORG, SETTINGS_APP);
        // models open in Vortigaunt's own viewer; the old external viewer's path is dropped
        settings.remove(KEY_MODEL_VIEWER);
        settings.remove(KEY_DARK_THEME);
        settings.setValue(KEY_STUDIOMDL, QDir::fromNativeSeparators(m_studioMdlEdit->text().trimmed()));
    }
    setUseOwnStudioMdl(m_ownStudioMdlCheck->isChecked());
    setDefaultExtractPath(m_extractPathEdit->text().trimmed());
    setDeveloperMode(m_developerModeCheck->isChecked());
	setDiscordRpcMode(m_discordRpcCheck->isChecked());


    accept();
}

QString SettingsDialog::getStudioMdlPath()
{
    const QString own = getOwnStudioMdlPath();
    if (getUseOwnStudioMdl()) return own;
    const QString bundled = getBundledStudioMdlPath();
    return QFileInfo(bundled).isFile() || own.isEmpty() ? bundled : own;
}

void SettingsDialog::setStudioMdlPath(const QString& path)
{
    if (path.isEmpty() || QFileInfo(path) == QFileInfo(getBundledStudioMdlPath())) return;
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    settings.setValue(KEY_STUDIOMDL, path);
    settings.setValue(KEY_OWN_STUDIOMDL, true);
}

QString SettingsDialog::getBundledStudioMdlPath()
{
#ifdef Q_OS_WIN
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("studiomdl.exe"));
#else
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("studiomdl"));
#endif
}

QString SettingsDialog::getOwnStudioMdlPath()
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    return settings.value(KEY_STUDIOMDL, "").toString();
}

bool SettingsDialog::getUseOwnStudioMdl()
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    return settings.value(KEY_OWN_STUDIOMDL, false).toBool();
}

void SettingsDialog::setUseOwnStudioMdl(bool enabled)
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    settings.setValue(KEY_OWN_STUDIOMDL, enabled);
}

QString SettingsDialog::getDefaultExtractPath()
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    return settings.value(KEY_EXTRACT_PATH, "").toString();
}

void SettingsDialog::setDefaultExtractPath(const QString& path)
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    settings.setValue(KEY_EXTRACT_PATH, path);
}

bool SettingsDialog::getDeveloperMode()
{
    return VortigauntLog::isDeveloperMode();
}

void SettingsDialog::setDeveloperMode(bool enabled)
{
    VortigauntLog::setDeveloperMode(enabled);
}

bool SettingsDialog::getDiscordRpcMode()
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    return settings.value(KEY_DISCORD_RPC, false).toBool();
}

void SettingsDialog::setDiscordRpcMode(bool enabled)
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    settings.setValue(KEY_DISCORD_RPC, enabled);
}

bool SettingsDialog::getMirrorUVY()
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
	// on by default: most plugin models (Metin2) need it, except face textures, some map textures and others
    return settings.value(KEY_MIRROR_UV_Y, true).toBool(); 
}

void SettingsDialog::setMirrorUVY(bool enabled)
{
    QSettings settings(SETTINGS_ORG, SETTINGS_APP);
    settings.setValue(KEY_MIRROR_UV_Y, enabled);
}

static bool isAppDirTrulyWritable()
{
    static bool checked = false;
    static bool isWritable = false;
    
    if (checked) return isWritable;
    
    QString appDir = QCoreApplication::applicationDirPath();
    QString testFile = QDir(appDir).filePath(".vortigaunt_write_test");
    QFile file(testFile);
    if (file.open(QIODevice::WriteOnly)) {
        file.close();
        file.remove();
        isWritable = true;
    } else {
        isWritable = false;
    }
    
    checked = true;
    return isWritable;
}

QString SettingsDialog::getDefaultOutputDir()
{
    QString appDir = QCoreApplication::applicationDirPath();
    
    // Check if portable (executable directory is truly writable)
    if (isAppDirTrulyWritable()) {
        return QDir(appDir).filePath("VortigauntOutput");
    }
    
    QString customPath = getDefaultExtractPath();
    if (!customPath.isEmpty()) {
        return QDir(customPath).filePath("VortigauntExtracted");
    }
    
    // MSI installed (Program Files), fallback to Desktop
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)).filePath("VortigauntExtracted");
}

QString SettingsDialog::getExtractedOutputDir()
{
    QString appDir = QCoreApplication::applicationDirPath();
    
    // Check if portable
    if (isAppDirTrulyWritable()) {
        return QDir(appDir).filePath("VortigauntExtracted");
    }
    
    QString customPath = getDefaultExtractPath();
    if (!customPath.isEmpty()) {
        return QDir(customPath).filePath("VortigauntExtracted");
    }
    
    // MSI installed (Program Files)
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)).filePath("VortigauntExtracted");
}

QString SettingsDialog::getLoLOutputDir(bool isDownloadFolder)
{
    QString appDir = QCoreApplication::applicationDirPath();
    
    // Check if portable
    if (isAppDirTrulyWritable()) {
        return QDir(appDir).filePath("VortigauntLoL");
    }
    
    QString customPath = getDefaultExtractPath();
    if (!customPath.isEmpty()) {
        return QDir(customPath).filePath("VortigauntExtracted/VortigauntLoL");
    }
    
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)).filePath("VortigauntExtracted/VortigauntLoL");
}

QString SettingsDialog::getOutputRootDir()
{

    if (isAppDirTrulyWritable()) {
        return QDir(QCoreApplication::applicationDirPath()).filePath("VortigauntOutput");
    }

    QString customPath = getDefaultExtractPath();
    if (!customPath.isEmpty()) {
        return QDir(customPath).filePath("VortigauntOutput");
    }

    // for Microsoft Installer
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)).filePath("VortigauntOutput");
}

QString SettingsDialog::getExtractStartDir()
{
    QString dir = getExtractedOutputDir();
    return QDir(dir).exists() ? dir : QDir::homePath();
}

#ifdef Q_OS_WIN
void SettingsDialog::updateThumbnailerStatus()
{
    if (!m_thumbnailerStatusLabel || !m_registerThumbnailerBtn || !m_unregisterThumbnailerBtn)
        return;

    HKEY hKey;
    LSTATUS status = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{C4066FE0-59CE-452D-B9B2-E7B6C8A604EA}", 0, KEY_READ, &hKey);
    bool isRegistered = (status == ERROR_SUCCESS);
    if (isRegistered)
    {
        RegCloseKey(hKey);
        m_thumbnailerStatusLabel->setText(tr("DTX Thumbnailer Status: Active"));
        m_thumbnailerStatusLabel->setStyleSheet("color: #4CAF50; font-weight: bold;");
        m_registerThumbnailerBtn->setEnabled(false);
        m_unregisterThumbnailerBtn->setEnabled(true);
    }
    else
    {
        m_thumbnailerStatusLabel->setText(tr("DTX Thumbnailer Status: Inactive"));
        m_thumbnailerStatusLabel->setStyleSheet("color: gray;");
        m_registerThumbnailerBtn->setEnabled(true);
        m_unregisterThumbnailerBtn->setEnabled(false);
    }
}

// Loads a shell-extension DLL from the application directory and calls
// DllRegisterServer / DllUnregisterServer on it. Returns true on success.
bool SettingsDialog::callThumbnailerDllFunction(const QString& dllFileName, const char* functionName)
{
    QString dllPath = QDir(QCoreApplication::applicationDirPath()).filePath(dllFileName);
    if (!QFile::exists(dllPath))
    {
        QMessageBox::critical(this, tr("Error"), tr("%1 not found in application directory:\n%2").arg(dllFileName, dllPath));
        return false;
    }

    QLibrary lib(dllPath);
    if (!lib.load())
    {
        QMessageBox::critical(this, tr("Error"), tr("Failed to load %1:\n%2").arg(dllFileName, lib.errorString()));
        return false;
    }

    typedef HRESULT(STDAPICALLTYPE* PFN_DllServerFunc)();
    auto fn = (PFN_DllServerFunc)lib.resolve(functionName);
    if (!fn)
    {
        QMessageBox::critical(this, tr("Error"), tr("%1 export not found in %2.").arg(QString::fromLatin1(functionName), dllFileName));
        return false;
    }

    HRESULT hr = fn();
    lib.unload();

    if (!SUCCEEDED(hr))
    {
        QMessageBox::critical(this, tr("Error"), tr("%1 failed for %2. HRESULT: 0x%3").arg(QString::fromLatin1(functionName), dllFileName, QString::number(hr, 16)));
        return false;
    }

    return true;
}

void SettingsDialog::onRegisterThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("DtxThumbnailProvider.dll"), "DllRegisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("DTX Thumbnailer has been successfully registered."));
    }
    updateThumbnailerStatus();
}

void SettingsDialog::onUnregisterThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("DtxThumbnailProvider.dll"), "DllUnregisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("DTX Thumbnailer has been successfully unregistered."));
    }
    updateThumbnailerStatus();
}

void SettingsDialog::updateVtfThumbnailerStatus()
{
    if (!m_vtfThumbnailerStatusLabel || !m_registerVtfThumbnailerBtn || !m_unregisterVtfThumbnailerBtn)
        return;

    HKEY hKey;
    LSTATUS status = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{8D2F7A31-4B6C-4E95-9A47-C1E52D80B6F3}", 0, KEY_READ, &hKey);
    bool isRegistered = (status == ERROR_SUCCESS);
    if (isRegistered)
    {
        RegCloseKey(hKey);
        m_vtfThumbnailerStatusLabel->setText(tr("VTF Thumbnailer Status: Active"));
        m_vtfThumbnailerStatusLabel->setStyleSheet("color: #4CAF50; font-weight: bold;");
        m_registerVtfThumbnailerBtn->setEnabled(false);
        m_unregisterVtfThumbnailerBtn->setEnabled(true);
    }
    else
    {
        m_vtfThumbnailerStatusLabel->setText(tr("VTF Thumbnailer Status: Inactive"));
        m_vtfThumbnailerStatusLabel->setStyleSheet("color: gray;");
        m_registerVtfThumbnailerBtn->setEnabled(true);
        m_unregisterVtfThumbnailerBtn->setEnabled(false);
    }
}

void SettingsDialog::onRegisterVtfThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("VtfThumbnailProvider.dll"), "DllRegisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("VTF Thumbnailer has been successfully registered."));
    }
    updateVtfThumbnailerStatus();
}

void SettingsDialog::onUnregisterVtfThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("VtfThumbnailProvider.dll"), "DllUnregisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("VTF Thumbnailer has been successfully unregistered."));
    }
    updateVtfThumbnailerStatus();
}

void SettingsDialog::updateMdlThumbnailerStatus()
{
    if (!m_mdlThumbnailerStatusLabel || !m_registerMdlThumbnailerBtn || !m_unregisterMdlThumbnailerBtn)
        return;

    HKEY hKey;
    LSTATUS status = RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\CLSID\\{7B1E5C42-9D3A-4F68-A7C5-2E90D4B61F83}", 0, KEY_READ, &hKey);
    bool isRegistered = (status == ERROR_SUCCESS);
    if (isRegistered)
    {
        RegCloseKey(hKey);
        m_mdlThumbnailerStatusLabel->setText(tr("MDL Thumbnailer Status: Active"));
        m_mdlThumbnailerStatusLabel->setStyleSheet("color: #4CAF50; font-weight: bold;");
        m_registerMdlThumbnailerBtn->setEnabled(false);
        m_unregisterMdlThumbnailerBtn->setEnabled(true);
    }
    else
    {
        m_mdlThumbnailerStatusLabel->setText(tr("MDL Thumbnailer Status: Inactive"));
        m_mdlThumbnailerStatusLabel->setStyleSheet("color: gray;");
        m_registerMdlThumbnailerBtn->setEnabled(true);
        m_unregisterMdlThumbnailerBtn->setEnabled(false);
    }
}

void SettingsDialog::onRegisterMdlThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("MdlThumbnailProvider.dll"), "DllRegisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("MDL Thumbnailer has been successfully registered."));
    }
    updateMdlThumbnailerStatus();
}

void SettingsDialog::onUnregisterMdlThumbnailer()
{
    if (callThumbnailerDllFunction(QStringLiteral("MdlThumbnailProvider.dll"), "DllUnregisterServer"))
    {
        QMessageBox::information(this, tr("Success"), tr("MDL Thumbnailer has been successfully unregistered."));
    }
    updateMdlThumbnailerStatus();
}

void SettingsDialog::updateContextMenuStatus()
{
    if (!m_contextMenuStatusLabel) return;
    const bool registered = ShellActionDialog::isContextMenuRegistered();
    m_contextMenuStatusLabel->setText(registered ? tr("Context Menu Status: Active") : tr("Context Menu Status: Inactive"));
    m_contextMenuStatusLabel->setStyleSheet(registered ? "color: #4CAF50; font-weight: bold;" : "color: gray;");
    m_registerContextMenuBtn->setEnabled(!registered);
    m_unregisterContextMenuBtn->setEnabled(registered);
}

void SettingsDialog::onRegisterContextMenu()
{
    if (ShellActionDialog::registerContextMenu())
        QMessageBox::information(this, tr("Success"), tr("The context menu has been registered. On Windows 11 it is under \"Show more options\"."));
    else
        QMessageBox::critical(this, tr("Error"), tr("The context menu could not be written to the registry."));
    updateContextMenuStatus();
}

void SettingsDialog::onUnregisterContextMenu()
{
    ShellActionDialog::unregisterContextMenu();
    QMessageBox::information(this, tr("Success"), tr("The context menu has been unregistered."));
    updateContextMenuStatus();
}
#endif



