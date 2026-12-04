// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#pragma once

#include <QDialog>

class QPlainTextEdit;
class QPushButton;
struct QCCompileResult;

// A QC or SMD opened at the line a compiler message names, which is marked; it can be fixed and saved here.
class SourceLineDialog : public QDialog
{
    Q_OBJECT
public:
    SourceLineDialog(const QString& path, int line, QWidget* parent = nullptr);

    // the file and line of a log line written as file(line): error: text
    static bool locate(const QString& logLine, QString& file, int& line);
    // opens the file of a log line at its line; false when the line names none
    static bool openFromLog(const QString& logLine, QWidget* parent);
    // a compile's errors and warnings as file(line) log lines, which a double click opens
    static void logMessages(const QCCompileResult& result);

private:
    void markLine(int line);
    bool save();

    QString m_path;
    QPlainTextEdit* m_text = nullptr;
    QPushButton* m_save = nullptr;
};
