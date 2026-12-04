// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "SourceLineDialog.h"

#include "core/QCFile.h"
#include "core/VortigauntLog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QTextBlock>
#include <QVBoxLayout>

SourceLineDialog::SourceLineDialog(const QString& path, int line, QWidget* parent)
    : QDialog(parent), m_path(path)
{
    setWindowTitle(QStringLiteral("%1 (%2)").arg(QFileInfo(path).fileName()).arg(line));
    resize(900, 600);
    auto* layout = new QVBoxLayout(this);
    auto* where = new QLabel(QDir::toNativeSeparators(path));
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(where);

    m_text = new QPlainTextEdit();
    m_text->setObjectName(QStringLiteral("sourceText"));
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    QFile file(path);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) m_text->setPlainText(QString::fromUtf8(file.readAll()));
    layout->addWidget(m_text, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    m_save = buttons->addButton(tr("Save"), QDialogButtonBox::ActionRole);
    m_save->setEnabled(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_save, &QPushButton::clicked, this, &SourceLineDialog::save);
    connect(m_text->document(), &QTextDocument::modificationChanged, m_save, &QPushButton::setEnabled);
    m_text->document()->setModified(false);
    markLine(line);
}

void SourceLineDialog::markLine(int line)
{
    const QTextBlock block = m_text->document()->findBlockByNumber(std::max(0, line - 1));
    if (!block.isValid()) return;
    QTextCursor cursor(block);
    QTextEdit::ExtraSelection mark;
    mark.format.setBackground(QColor(255, 80, 80, 90));
    mark.format.setProperty(QTextFormat::FullWidthSelection, true);
    mark.cursor = cursor;
    m_text->setExtraSelections({ mark });
    m_text->setTextCursor(cursor);
    m_text->centerCursor();
}

bool SourceLineDialog::save()
{
    QFile file(m_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        QMessageBox::warning(this, windowTitle(), tr("%1 could not be saved.").arg(QDir::toNativeSeparators(m_path)));
        return false;
    }
    file.write(m_text->toPlainText().toUtf8());
    m_text->document()->setModified(false);
    VortigauntLog::Vortigaunt_Printf(QStringLiteral("Saved %1").arg(QDir::toNativeSeparators(m_path)));
    return true;
}

bool SourceLineDialog::locate(const QString& logLine, QString& file, int& line)
{
    // a full path from its drive, else what follows the log's [time]
    static const QRegularExpression drive(QStringLiteral("([A-Za-z]:[\\\\/].*?)\\((\\d+)\\): (?:error|warning):"));
    static const QRegularExpression plain(QStringLiteral("^\\s*(?:\\[[^\\]]*\\]\\s*)?(.+?)\\((\\d+)\\): (?:error|warning):"));
    QRegularExpressionMatch match = drive.match(logLine);
    if (!match.hasMatch()) match = plain.match(logLine);
    if (!match.hasMatch()) return false;
    file = match.captured(1).trimmed();
    line = match.captured(2).toInt();
    return QFileInfo(file).isFile();
}

bool SourceLineDialog::openFromLog(const QString& logLine, QWidget* parent)
{
    QString file;
    int line = 0;
    if (!locate(logLine, file, line)) return false;
    auto* dialog = new SourceLineDialog(file, line, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
    return true;
}

void SourceLineDialog::logMessages(const QCCompileResult& result)
{
    for (const std::string& source : result.Converted)
        VortigauntLog::Vortigaunt_Printf(QStringLiteral("Converted to SMD for compiling: %1").arg(QString::fromStdString(source)));
    bool located = false;
    for (const QCMessage& message : result.Messages)
    {
        const QString color = message.IsError ? QStringLiteral("^1") : QStringLiteral("^3");
        const QString kind = message.IsError ? QStringLiteral("error") : QStringLiteral("warning");
        if (message.File.empty())
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1studiomdl: %2: %3").arg(color, kind, QString::fromStdString(message.Text)));
        else if (message.Line > 0)
        {
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1%2(%3): %4: %5")
                                                 .arg(color, QDir::toNativeSeparators(QString::fromStdString(message.File)))
                                                 .arg(message.Line)
                                                 .arg(kind, QString::fromStdString(message.Text)));
            located = true;
        }
        else
            VortigauntLog::Vortigaunt_Printf(QStringLiteral("%1%2: %3: %4").arg(color, QDir::toNativeSeparators(QString::fromStdString(message.File)), kind,
                                                                              QString::fromStdString(message.Text)));
    }
    if (located) VortigauntLog::Vortigaunt_Printf(QStringLiteral("Double-click a file(line) line of the log to open the file there"));
}
