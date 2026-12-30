// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "QCFile.h"
#include <filesystem>
#include <map>
#include "VortigauntVersion.h"
#include "converters/DffConverter.h"
#include "converters/FbxGlbConverter.h"
#include "utils/FileIO.h"
#ifdef QT_CORE_LIB
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>
#endif

void QCFile::AddSequence(const std::string& name, const std::string& smdPath, int fps)
{
    QCSequence seq;
    seq.Name = name;
    seq.SmdPath = smdPath;
    seq.Fps = fps;
    m_sequences.push_back(seq);
}

std::vector<QCMessage> QCFile::ParseMessages(const std::string& output)
{
    std::vector<QCMessage> messages;
#ifdef QT_CORE_LIB
    static const QRegularExpression located(QStringLiteral("^(.+?)\\((\\d+)\\): (error|warning): (.*)$"));
    static const QRegularExpression named(QStringLiteral("^(.+?): (error|warning): (.*)$"));
    for (const QString& raw : QString::fromStdString(output).split(QLatin1Char('\n')))
    {
        const QString line = raw.trimmed();
        QCMessage message;
        QRegularExpressionMatch match = located.match(line);
        if (match.hasMatch())
        {
            message.File = match.captured(1).toStdString();
            message.Line = match.captured(2).toInt();
            message.IsError = match.captured(3) == QLatin1String("error");
            message.Text = match.captured(4).toStdString();
        }
        else if ((match = named.match(line)).hasMatch())
        {
            // "studiomdl: error:" names the program, not a file
            if (match.captured(1) != QLatin1String("studiomdl")) message.File = match.captured(1).toStdString();
            message.IsError = match.captured(2) == QLatin1String("error");
            message.Text = match.captured(3).toStdString();
        }
        else
            continue;
        messages.push_back(message);
    }
#else
    (void)output;
#endif
    return messages;
}

#ifdef QT_CORE_LIB
namespace {

bool IsConvertibleModel(const QString& name)
{
    const QString suffix = QFileInfo(name).suffix().toLower();
    return suffix == QLatin1String("fbx") || suffix == QLatin1String("glb") || suffix == QLatin1String("gltf") || suffix == QLatin1String("obj") ||
           suffix == QLatin1String("dff");
}

// The QC as studiomdl can read it: each FBX, GLB, OBJ or DFF it names becomes an SMD in vortigaunt_converted next to it,
// and a copy of the QC names those. Returns the copy, written next to the QC, or an empty string when the QC needs none.
QString ConvertSources(const QFileInfo& qc, std::vector<std::string>& converted, std::string& error)
{
    QFile file(qc.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    QStringList lines = QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));
    file.close();

    // files are named from $cd, itself from the QC's folder
    static const QRegularExpression cdPattern(QStringLiteral("^\\s*\\$cd\\s+\"?([^\"\\r\\n]+?)\"?\\s*$"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression cdTexturePattern(QStringLiteral("^\\s*\\$cdtexture\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression token(QStringLiteral("\"([^\"]+)\"|(\\S+)"));
    const QDir qcFolder(qc.absolutePath());
    QString cd = QStringLiteral(".");
    bool namesTextureFolders = false;
    for (const QString& line : lines)
    {
        const QRegularExpressionMatch match = cdPattern.match(line);
        if (match.hasMatch()) cd = match.captured(1).trimmed();
        if (cdTexturePattern.match(line).hasMatch()) namesTextureFolders = true;
    }
    const QDir cdFolder(QDir::cleanPath(qcFolder.filePath(cd)));

    std::map<QString, QString> done;
    QStringList textureFolders;
    bool changed = false;
    for (int i = 0; i < lines.size(); ++i)
    {
        const QString trimmed = lines[i].trimmed();
        if (trimmed.startsWith(QStringLiteral("//")) || trimmed.startsWith(QLatin1Char(';')) || trimmed.startsWith(QLatin1Char('#'))) continue;
        const bool animation = trimmed.startsWith(QStringLiteral("$sequence"), Qt::CaseInsensitive);
        QString rewritten;
        int from = 0;
        QRegularExpressionMatchIterator it = token.globalMatch(lines[i]);
        while (it.hasNext())
        {
            const QRegularExpressionMatch match = it.next();
            const QString name = match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
            if (name.startsWith(QStringLiteral("//"))) break;
            if (!IsConvertibleModel(name)) continue;
            const QString source = cdFolder.filePath(name);
            if (!QFileInfo(source).isFile())
            {
                error = QStringLiteral("%1(%2): %3 does not exist").arg(qc.fileName()).arg(i + 1).arg(QDir::toNativeSeparators(source)).toStdString();
                return QString();
            }
            const QString key = QFileInfo(source).absoluteFilePath().toLower() + (animation ? QStringLiteral("|animation") : QString());
            QString smd = done.count(key) ? done[key] : QString();
            if (smd.isEmpty())
            {
                const QString out = cdFolder.filePath(QStringLiteral("vortigaunt_converted/") + QFileInfo(source).fileName());
                QDir(out).removeRecursively();
                QDir().mkpath(out);
                if (QFileInfo(source).suffix().compare(QLatin1String("dff"), Qt::CaseInsensitive) == 0)
                {
                    DffConverter converter;
                    const DffConvertReport report = converter.Convert(source.toStdString(), out.toStdString());
                    if (!report.ok)
                    {
                        error = QStringLiteral("%1(%2): %3 could not be converted: %4").arg(qc.fileName()).arg(i + 1).arg(name, QString::fromStdString(report.error)).toStdString();
                        return QString();
                    }
                    smd = QString::fromStdString(report.smdPath);
                }
                else
                {
                    FbxGlbConvertOptions options;
                    options.writeQC = false;
                    FbxGlbConverter converter;
                    const FbxGlbConvertReport report = converter.Convert(source.toStdString(), out.toStdString(), options);
                    if (!report.ok)
                    {
                        error = QStringLiteral("%1(%2): %3 could not be converted: %4").arg(qc.fileName()).arg(i + 1).arg(name, QString::fromStdString(report.error)).toStdString();
                        return QString();
                    }
                    // an animation is its first take, or failing that the pose it stands in
                    const QDir made(QString::fromStdString(report.outputFolder));
                    if (animation && !report.animations.empty())
                        smd = made.filePath(QString::fromStdString(report.animations.front().file) + QStringLiteral(".smd"));
                    else if (animation && !report.skeletonSmd.empty())
                        smd = QString::fromStdString(report.skeletonSmd);
                    else
                        smd = QString::fromStdString(report.referenceSmd);
                    if (smd.isEmpty())
                    {
                        error = QStringLiteral("%1(%2): %3 has no mesh to make a body of").arg(qc.fileName()).arg(i + 1).arg(name).toStdString();
                        return QString();
                    }
                }
                done[key] = smd;
                converted.push_back(QDir::toNativeSeparators(source).toStdString());
                const QString folder = qcFolder.relativeFilePath(QFileInfo(smd).absolutePath());
                if (!textureFolders.contains(folder)) textureFolders << folder;
            }
            // studiomdl adds .smd itself
            QString relative = cdFolder.relativeFilePath(smd);
            if (relative.endsWith(QStringLiteral(".smd"), Qt::CaseInsensitive)) relative.chop(4);
            rewritten += lines[i].mid(from, match.capturedStart(0) - from) + QLatin1Char('"') + relative + QLatin1Char('"');
            from = match.capturedEnd(0);
            changed = true;
        }
        if (from > 0) lines[i] = rewritten + lines[i].mid(from);
    }
    if (!changed) return QString();

    // the converted textures are next to their SMDs; at the end, so the lines keep their numbers
    QString tail = QStringLiteral("\n$cdtexture");
    if (!namesTextureFolders) tail += QStringLiteral(" \"") + qcFolder.relativeFilePath(cdFolder.absolutePath()) + QLatin1Char('"');
    for (const QString& folder : textureFolders) tail += QStringLiteral(" \"") + folder + QLatin1Char('"');
    const QString copy = qcFolder.filePath(qc.completeBaseName() + QStringLiteral(".vortigaunt.qc"));
    QFile out(copy);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        error = "Could not write " + QDir::toNativeSeparators(copy).toStdString();
        return QString();
    }
    out.write((lines.join(QLatin1Char('\n')) + tail + QLatin1Char('\n')).toUtf8());
    return copy;
}

}  // namespace
#endif

QCCompileResult QCFile::Compile(const std::string& studiomdlPath, const std::string& qcPath, const std::atomic<bool>* cancel, const std::vector<std::string>& flags)
{
    QCCompileResult result;
#ifdef QT_CORE_LIB
    const QFileInfo compiler(QString::fromStdString(studiomdlPath));
    const QFileInfo qc(QString::fromStdString(qcPath));
    if (studiomdlPath.empty() || !compiler.isFile())
    {
        result.Error = "studiomdl was not found. Set its location in Settings.";
        return result;
    }
    if (!qc.isFile())
    {
        result.Error = "The QC file does not exist: " + qcPath;
        return result;
    }

    // Which model the QC makes, to check afterwards that it really was made.
    QString modelName;
    {
        QFile file(qc.absoluteFilePath());
        if (file.open(QIODevice::ReadOnly | QIODevice::Text))
        {
            static const QRegularExpression pattern(QStringLiteral("^\\s*\\$modelname\\s+\"?([^\"\\r\\n]+)\"?"),
                                                    QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
            const QRegularExpressionMatch match = pattern.match(QString::fromUtf8(file.readAll()));
            if (match.hasMatch())
            {
                modelName = match.captured(1).trimmed();
            }
        }
    }
    const QDateTime started = QDateTime::currentDateTime().addSecs(-2);

    std::string convertError;
    const QString copy = ConvertSources(qc, result.Converted, convertError);
    if (!convertError.empty())
    {
        result.Error = convertError;
        return result;
    }
    struct RemoveCopy
    {
        QString path;
        ~RemoveCopy()
        {
            if (!path.isEmpty()) QFile::remove(path);
        }
    } removeCopy{ copy };

    QProcess process;
    process.setWorkingDirectory(qc.absolutePath());
    process.setProcessChannelMode(QProcess::MergedChannels);
    QStringList arguments;
    for (const std::string& flag : flags) arguments << QString::fromStdString(flag);
    arguments << (copy.isEmpty() ? qc.fileName() : QFileInfo(copy).fileName());
    process.start(compiler.absoluteFilePath(), arguments);
    if (!process.waitForStarted(10000))
    {
        result.Error = "studiomdl could not be started: " + process.errorString().toStdString();
        return result;
    }
    process.closeWriteChannel();
    QElapsedTimer running;
    running.start();
    while (!process.waitForFinished(100) && process.state() != QProcess::NotRunning)
    {
        const bool cancelled = cancel && *cancel;
        if (!cancelled && running.elapsed() < 10 * 60 * 1000) continue;
        process.kill();
        process.waitForFinished(3000);
        result.Error = cancelled ? "studiomdl was stopped." : "studiomdl did not finish within ten minutes and was stopped.";
        return result;
    }
    QString output = QString::fromLocal8Bit(process.readAll());
    // messages about the copy are about the QC: the copy keeps its lines
    if (!copy.isEmpty())
    {
        output.replace(QDir::toNativeSeparators(copy), QDir::toNativeSeparators(qc.absoluteFilePath()), Qt::CaseInsensitive);
        output.replace(QFileInfo(copy).fileName(), qc.fileName(), Qt::CaseInsensitive);
    }
    result.Output = output.toStdString();
    result.Messages = ParseMessages(result.Output);

    QString modelPath;
    if (!modelName.isEmpty())
    {
        modelPath = QDir(qc.absolutePath()).absoluteFilePath(modelName);
    }
    const QFileInfo model(modelPath);
    const bool written = !modelPath.isEmpty() && model.isFile() && model.lastModified() >= started;

    // studiomdl announces a failure in its output; older builds still exit with 0.
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 ||
        output.contains(QStringLiteral("ERROR")) || (!modelPath.isEmpty() && !written))
    {
        // the reason is the first located error, else what follows the error banner, else the last thing said
        QString reason;
        for (const QCMessage& message : result.Messages)
        {
            if (!message.IsError) continue;
            reason = QString::fromStdString(message.Text);
            if (!message.File.empty())
                reason = (message.Line > 0 ? QStringLiteral("%1(%2): ").arg(QFileInfo(QString::fromStdString(message.File)).fileName()).arg(message.Line)
                                           : QFileInfo(QString::fromStdString(message.File)).fileName() + QStringLiteral(": ")) + reason;
            break;
        }
        const QStringList lines = output.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
        for (int i = 0; i < lines.size() && reason.isEmpty(); i++)
        {
            if (lines[i].contains(QStringLiteral("ERROR")) && i + 1 < lines.size())
            {
                reason = lines[i + 1].trimmed();
                break;
            }
        }
        // a crash leaves its last output cut off
        if (reason.isEmpty() && process.exitStatus() == QProcess::CrashExit)
        {
            reason = QStringLiteral("studiomdl crashed (0x%1)").arg(static_cast<quint32>(process.exitCode()), 8, 16, QLatin1Char('0'));
            if (lines.size() > 1) reason += QStringLiteral(" after \"%1\"").arg(lines[lines.size() - 2].trimmed());
        }
        if (reason.isEmpty() && !lines.isEmpty())
        {
            reason = lines.last().trimmed();
        }
        result.Error = reason.isEmpty() ? std::string("studiomdl failed without saying why.") : reason.toStdString();
        return result;
    }

    result.Ok = true;
    result.ModelPath = QDir::toNativeSeparators(modelPath).toStdString();
#else
    (void)studiomdlPath;
    (void)qcPath;
    (void)flags;
    result.Error = "Compiling is only available in the GUI build.";
#endif
    return result;
}

void QCFile::AddBody(const std::string& name, const std::string& smdPath)
{
    m_bodies.push_back({ name, smdPath });
}

void QCFile::AddController(int index, const std::string& bone, const std::string& axis, float start, float end)
{
    m_controllers.push_back({ index, bone, axis, start, end });
}

void QCFile::AddBodyGroup(const std::string& name, const std::vector<std::string>& smdPaths)
{
    m_bodyGroups.push_back({ name, smdPaths });
}

void QCFile::AddAttachment(int index, const std::string& bone, float x, float y, float z)
{
    QCAttachment attachment;
    attachment.Index = index;
    attachment.Bone = bone;
    attachment.X = x;
    attachment.Y = y;
    attachment.Z = z;
    m_attachments.push_back(attachment);
}

void QCFile::AddTextureRenderMode(const std::string& texture, const std::string& mode)
{
    m_renderModes.push_back({ texture, mode });
}

bool QCFile::Write(const std::string& outputPath)
{
    std::ofstream file(FileIO::toPath(outputPath));
    if (!file.is_open())
    {
        m_error = "Failed to create QC file: " + outputPath;
        return false;
    }


    file << "// Created by VortigauntTool ver " << VORTIGAUNT_VERSION_STRING << "\n\n";

    file << "$modelname \"" << m_settings.ModelName << "\"\n";
    
    file << "$cd \".\"\n";
    file << "$cdtexture \".\"\n";
    file << "$cliptotextures\n";
    
    file << "$scale " << m_settings.Scale << "\n\n";

    if (m_bodies.empty() && m_bodyGroups.empty())
    {
        file << "$bodygroup \"studio\"\n";
        file << "{\n";
        file << "\tstudio \"" << m_settings.MeshName << "\"\n";
        file << "}\n\n";
    }
    else
    {
        for (const auto& body : m_bodies)
        {
            file << "$body \"" << body.Name << "\" \"" << body.SmdPath << "\"\n";
        }
        for (const auto& group : m_bodyGroups)
        {
            file << "$bodygroup \"" << group.Name << "\"\n{\n";
            for (const auto& smd : group.SmdPaths)
            {
                if (smd == "blank")
                    file << "\tblank\n";
                else
                    file << "\tstudio \"" << smd << "\"\n";
            }
            file << "}\n";
        }
        file << "\n";
    }

    for (const auto& mode : m_renderModes)
    {
        file << "$texrendermode \"" << mode.Texture << "\" " << mode.Mode << "\n";
    }
    for (const auto& attachment : m_attachments)
    {
        file << "$attachment " << attachment.Index << " \"" << attachment.Bone << "\" "
             << attachment.X << " " << attachment.Y << " " << attachment.Z << "\n";
    }
    for (const auto& controller : m_controllers)
    {
        file << "$controller " << controller.Index << " \"" << controller.Bone << "\" " << controller.Axis << " "
             << controller.Start << " " << controller.End << "\n";
    }
    if (!m_renderModes.empty() || !m_attachments.empty() || !m_controllers.empty())
    {
        file << "\n";
    }


    //maybe useless  to write, but who cares
    file << "$flags 0\n\n";
    file << "$cbox 0 0 0 0 0 0\n";
    file << "$bbox 0 0 0 0 0 0\n";

    if (m_sequences.empty())
    {
        // If no animations, create a default "idle" 
        file << "\n$sequence \"idle\" {\n";
        file << "\t\"" << m_settings.MeshName << "\"\n";
        file << "\tfps " << m_settings.Fps << "\n";
        file << "}\n";
    }
    else
    {
        for (const auto& seq : m_sequences)
        {
            file << "$sequence \"" << seq.Name << "\" {\n";
            file << "\t\"" << seq.SmdPath << "\"\n";
            file << "\tfps " << seq.Fps << "\n";
            file << "}\n";
        }
    }

    file.close();
    return true;
}
