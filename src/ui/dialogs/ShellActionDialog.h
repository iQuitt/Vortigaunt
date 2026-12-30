// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include "core/mdl/StudioDecompiler.h"

#include <QDialog>
#include <QStringList>
#include <atomic>
#include <string>
#include <thread>
#include <vector>

class QListWidget;
class QListWidgetItem;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

// Work on a list of files with their outcome: decompile, compile or convert. Explorer's context menu starts it at once
// on the files it was given; as a panel of the main window it waits for its button
class ShellActionDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ShellActionDialog(const QString& action, QWidget* parent = nullptr, bool panel = false);
    ~ShellActionDialog() override;

    void addFiles(const QStringList& files);
    // works on every file in the list, again when it was done before
    void start();
    bool isBusy() const { return m_busy; }

    // runs a context menu command; files of the same command from other Explorer launches join the first window
    static int run(const QString& action, const QStringList& files);

#ifdef Q_OS_WIN
    // the VortigauntTool submenu on .mdl, .qc, .fbx and .glb files, for this user
    static bool registerContextMenu();
    static void unregisterContextMenu();
    static bool isContextMenuRegistered();
#endif

public slots:
    void reject() override;

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct Outcome
    {
        bool ok = false;
        QString summary, details, folder, model;
    };

    QStringList suffixes() const;
    QListWidgetItem* itemOf(const QString& path) const;
    void enqueue(QListWidgetItem* item);
    void setBusy(bool busy);
    void processNext();
    void finish(QListWidgetItem* item, const Outcome& outcome);
    void showItem();
    Outcome work(const QString& file, const QString& studiomdl) const;

    QString m_action;
    QStringList m_queue;
    bool m_panel = false;
    bool m_busy = false;
    std::thread m_worker;
    std::atomic<bool> m_cancel{ false };
    // the saved options, read before a file's work begins
    DecompileOptions m_decompile;
    QString m_decompileFolder;
    std::vector<std::string> m_flags;
    int m_overwrite = -1;  // the answer to an existing output folder, once asked

    QListWidget* m_list = nullptr;
    QPlainTextEdit* m_details = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_addButton = nullptr;
    QPushButton* m_clearButton = nullptr;
    QPushButton* m_runButton = nullptr;
    QPushButton* m_openButton = nullptr;
    QPushButton* m_viewButton = nullptr;
};
