// Copyright (C) 2026 iQuit (https://github.com/iQuitt) 
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "SteamWorkshopDownloader.h"

#include <QRegularExpression>
#include <QUrlQuery>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFileInfo>
#include <QThread>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QEventLoop>
#include <QTimer>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#include <softpub.h>
#include <wintrust.h>
#pragma comment(lib, "wintrust.lib")
#pragma comment(lib, "crypt32.lib")
#endif

static const char* kUserAgent = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/122.0.0.0 Safari/537.36";

static QByteArray httpReq(const QString& urlStr, const QByteArray& postData = QByteArray(), const QString& contentType = QString())
{
    QNetworkAccessManager manager;
    QNetworkRequest request{QUrl(urlStr)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    if (!contentType.isEmpty()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
    } else if (!postData.isEmpty()) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    } else {
        request.setRawHeader("Cookie", "birthtime=0; wants_mature_content=1;");
    }

    QNetworkReply* reply = postData.isEmpty() ? manager.get(request) : manager.post(request, postData);

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    QByteArray responseData;
    if (reply->error() == QNetworkReply::NoError) {
        responseData = reply->readAll();
    }
    reply->deleteLater();
    return responseData;
}

static bool downloadFileHttp(const QString& urlStr, const QString& destinationPath, std::function<void(qint64, qint64)> progressCb, std::atomic<bool>* cancelFlag)
{
    QFile outFile(destinationPath);
    if (!outFile.open(QIODevice::WriteOnly)) {
        return false;
    }

    QNetworkAccessManager manager;
    QNetworkRequest request{QUrl(urlStr)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = manager.get(request);

    qint64 bytesDownloaded = 0;
    QObject::connect(reply, &QNetworkReply::readyRead, [&]() {
        QByteArray chunk = reply->readAll();
        bytesDownloaded += chunk.size();
        outFile.write(chunk);
    });
    if (progressCb) {
        QObject::connect(reply, &QNetworkReply::downloadProgress, [progressCb](qint64 received, qint64 total) {
            progressCb(received, total);
        });
    }

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    QTimer cancelTimer;
    if (cancelFlag) {
        QObject::connect(&cancelTimer, &QTimer::timeout, [&]() {
            if (cancelFlag->load()) {
                reply->abort();
            }
        });
        cancelTimer.start(200);
    }

    loop.exec();
    outFile.close();

    bool success = (reply->error() == QNetworkReply::NoError) && bytesDownloaded > 0;
    reply->deleteLater();
    return success;
}

QString SteamWorkshopDownloader::steamCmdFolder()
{
    // beside a portable program; an installed one may not write to its own folder
    const QDir programDir(QCoreApplication::applicationDirPath());
    if (QTemporaryFile(programDir.filePath(QStringLiteral("steamcmd_XXXXXX"))).open())
        return programDir.filePath(QStringLiteral("steamcmd"));
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)).filePath(QStringLiteral("steamcmd"));
}

bool SteamWorkshopDownloader::isSignedByValve(const QString& exePath)
{
#ifdef _WIN32
    const std::wstring path = QDir::toNativeSeparators(exePath).toStdWString();
    WINTRUST_FILE_INFO file{};
    file.cbStruct = sizeof(file);
    file.pcwszFilePath = path.c_str();
    WINTRUST_DATA trust{};
    trust.cbStruct = sizeof(trust);
    trust.dwUIChoice = WTD_UI_NONE;
    trust.fdwRevocationChecks = WTD_REVOKE_NONE;
    trust.dwUnionChoice = WTD_CHOICE_FILE;
    trust.pFile = &file;
    trust.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const HWND noWindow = static_cast<HWND>(INVALID_HANDLE_VALUE);
    bool valve = false;
    if (WinVerifyTrust(noWindow, &action, &trust) == ERROR_SUCCESS)
    {
        CRYPT_PROVIDER_DATA* provider = WTHelperProvDataFromStateData(trust.hWVTStateData);
        CRYPT_PROVIDER_SGNR* signer = provider ? WTHelperGetProvSignerFromChain(provider, 0, FALSE, 0) : nullptr;
        CRYPT_PROVIDER_CERT* cert = signer ? WTHelperGetProvCertFromChain(signer, 0) : nullptr;
        wchar_t name[128] = {};
        char organization[] = szOID_ORGANIZATION_NAME;
        if (cert && CertGetNameStringW(cert->pCert, CERT_NAME_ATTR_TYPE, 0, organization, name, 128) > 1)
            valve = wcscmp(name, L"Valve") == 0 || wcscmp(name, L"Valve Corp.") == 0;  // the installer's and the updated one's
    }
    trust.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(noWindow, &action, &trust);
    return valve;
#else
    Q_UNUSED(exePath);
    return true;
#endif
}

SteamWorkshopDownloader::SteamWorkshopDownloader(QObject* parent)
    : QObject(parent)
{
}

uint64_t SteamWorkshopDownloader::extractWorkshopId(const QString& inputStr)
{
    QString trimmed = inputStr.trimmed();
    if (trimmed.isEmpty()) return 0;

    bool ok = false;
    uint64_t rawId = trimmed.toULongLong(&ok);
    if (ok && rawId > 0) {
        return rawId;
    }
    QRegularExpression rx(QStringLiteral("(?:id=|filedetails/\\?id=)(\\d+)"));
    QRegularExpressionMatch match = rx.match(trimmed);
    if (match.hasMatch()) {
        return match.captured(1).toULongLong();
    }

    return 0;
}

void SteamWorkshopDownloader::fetchItemDetails(uint64_t publishedFileId)
{
    if (publishedFileId == 0) {
        WorkshopItemDetails details;
        details.success = false;
        details.errorMessage = QStringLiteral("Invalid Workshop Item ID.");
        emit detailsFetched(details);
        return;
    }

    QThread* worker = QThread::create([this, publishedFileId]() {
        QByteArray body = "itemcount=1&publishedfileids[0]=" + QByteArray::number(publishedFileId);
        QByteArray respData = httpReq(QStringLiteral("https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/"), body);

        WorkshopItemDetails details;
        if (respData.isEmpty()) {
            details.success = false;
            details.errorMessage = QStringLiteral("Connection failed or remote host closed connection.");
            QMetaObject::invokeMethod(this, [this, details]() {
                emit detailsFetched(details);
            });
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(respData);
        if (doc.isNull() || !doc.isObject()) {
            details.success = false;
            details.errorMessage = QStringLiteral("Invalid JSON response from Steam API.");
            QMetaObject::invokeMethod(this, [this, details]() {
                emit detailsFetched(details);
            });
            return;
        }

        QJsonObject rootObj = doc.object();
        QJsonObject responseObj = rootObj[QStringLiteral("response")].toObject();
        QJsonArray detailsArr = responseObj[QStringLiteral("publishedfiledetails")].toArray();

        if (detailsArr.isEmpty()) {
            details.success = false;
            details.errorMessage = QStringLiteral("Item details not found in Steam response.");
            QMetaObject::invokeMethod(this, [this, details]() {
                emit detailsFetched(details);
            });
            return;
        }

        QJsonObject itemObj = detailsArr[0].toObject();
        int result = itemObj[QStringLiteral("result")].toInt();

        if (result != 1) {
            details.success = false;
            details.errorMessage = QString(QStringLiteral("Steam API returned result code %1 (Item may be private or removed).")).arg(result);
            QMetaObject::invokeMethod(this, [this, details]() {
                emit detailsFetched(details);
            });
            return;
        }

        details.success = true;
        details.publishedFileId = itemObj[QStringLiteral("publishedfileid")].toString().toULongLong();
        details.appId = itemObj[QStringLiteral("creator_app_id")].toInt();
        if (details.appId == 0) {
            details.appId = itemObj[QStringLiteral("consumer_app_id")].toInt();
        }
        details.title = itemObj[QStringLiteral("title")].toString();
        details.description = itemObj[QStringLiteral("description")].toString();
        details.fileUrl = itemObj[QStringLiteral("file_url")].toString();
        details.previewUrl = itemObj[QStringLiteral("preview_url")].toString();
        details.fileName = itemObj[QStringLiteral("filename")].toString();
        details.fileSize = itemObj[QStringLiteral("file_size")].toVariant().toLongLong();
        details.timeCreated = itemObj[QStringLiteral("time_created")].toInt();
        details.timeUpdated = itemObj[QStringLiteral("time_updated")].toInt();

        QMetaObject::invokeMethod(this, [this, details]() {
            emit detailsFetched(details);
        });
    });

    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void SteamWorkshopDownloader::downloadPreviewImage(const QString& previewUrl)
{
    if (previewUrl.isEmpty()) return;

    QThread* worker = QThread::create([this, previewUrl]() {
        QByteArray data = httpReq(previewUrl);
        if (!data.isEmpty()) {
            QImage image;
            image.loadFromData(data);
            if (!image.isNull()) {
                QMetaObject::invokeMethod(this, [this, image]() {
                    emit previewDownloaded(image);
                });
            }
        }
    });

    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void SteamWorkshopDownloader::downloadFile(const QString& fileUrl, const QString& destinationPath, uint32_t appId, uint64_t publishedFileId)
{
    Q_UNUSED(fileUrl);

    if (publishedFileId == 0) {
        emit downloadFinished(false, destinationPath, QStringLiteral("Invalid Published File ID."));
        return;
    }

    QThread* worker = QThread::create([this, appId, publishedFileId, destinationPath]() {
        const QString steamCmdFolder = SteamWorkshopDownloader::steamCmdFolder();
        QString steamCmdExe = QDir(steamCmdFolder).filePath(QStringLiteral("steamcmd.exe"));

        // If SteamCMD is missing, auto-download official steamcmd.zip
        if (!QFile::exists(steamCmdExe)) {
            QMetaObject::invokeMethod(this, [this]() {
                emit downloadStatusMessage(QStringLiteral("SteamCMD not found. Auto-downloading SteamCMD..."));
            });

            QDir().mkpath(steamCmdFolder);
            QString zipPath = QDir(steamCmdFolder).filePath(QStringLiteral("steamcmd.zip"));

#ifdef _WIN32
            bool downloaded = downloadFileHttp(
                QStringLiteral("https://steamcdn-a.akamaihd.net/client/installer/steamcmd.zip"), zipPath, nullptr, nullptr
            );

            if (downloaded && QFile::exists(zipPath)) {
                QMetaObject::invokeMethod(this, [this]() {
                    emit downloadStatusMessage(QStringLiteral("Extracting SteamCMD package..."));
                });

                QProcess unzipProc;
                QString cmd = QString(QStringLiteral("Expand-Archive -Path '%1' -DestinationPath '%2' -Force"))
                    .arg(QString(zipPath).replace(QLatin1Char('\''), QStringLiteral("''")),
                         QString(steamCmdFolder).replace(QLatin1Char('\''), QStringLiteral("''")));

                unzipProc.start(QStringLiteral("powershell"), QStringList() << QStringLiteral("-NoProfile") << QStringLiteral("-Command") << cmd);
                unzipProc.waitForFinished(30000);

                QFile::remove(zipPath);
            }
#endif
        }

        if (!QFile::exists(steamCmdExe)) {
            QMetaObject::invokeMethod(this, [this, destinationPath]() {
                emit downloadFinished(false, destinationPath, QStringLiteral("SteamCMD could not be found."));
            });
            return;
        }

        if (!isSignedByValve(steamCmdExe)) {
            QMetaObject::invokeMethod(this, [this, destinationPath, steamCmdExe]() {
                emit downloadFinished(false, destinationPath, QStringLiteral("%1 is not signed by Valve and was not started. Delete it and try again.").arg(QDir::toNativeSeparators(steamCmdExe)));
            });
            return;
        }

        QMetaObject::invokeMethod(this, [this]() {
            emit downloadStatusMessage(QStringLiteral("Downloading item via SteamCMD..."));
        });

        QProcess proc;
        proc.setWorkingDirectory(QFileInfo(steamCmdExe).absolutePath());
#ifdef _WIN32
        proc.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
        });
#endif

        QStringList args;
        args << QStringLiteral("+force_install_dir") << QStringLiteral("./content")
             << QStringLiteral("+login") << QStringLiteral("anonymous")
             << QStringLiteral("+workshop_download_item") << QString::number(appId) << QString::number(publishedFileId)
             << QStringLiteral("+quit");

        proc.start(steamCmdExe, args);

        QRegularExpression progRx(QStringLiteral("(\\d+)%"));
        QString lastOutput;

        while (proc.state() != QProcess::NotRunning) {
            proc.waitForReadyRead(300);
            QByteArray outData = proc.readAllStandardOutput() + proc.readAllStandardError();
            if (!outData.isEmpty()) {
                QString outStr = QString::fromUtf8(outData);
                lastOutput += outStr;

                QRegularExpressionMatch m = progRx.match(outStr);
                if (m.hasMatch()) {
                    int pct = m.captured(1).toInt();
                    QMetaObject::invokeMethod(this, [this, pct]() {
                        emit downloadProgress(pct, 100);
                    });
                }
            }
        }
        proc.waitForFinished(180000);

        // only this item's own folder: the items downloaded before stay in SteamCMD's content folder too
        const QDir steamCmdDir(QFileInfo(steamCmdExe).absolutePath());
        const QString itemPath = QStringLiteral("steamapps/workshop/content/%1/%2").arg(appId).arg(publishedFileId);
        QString itemFolder = steamCmdDir.filePath(QStringLiteral("content/") + itemPath);
        if (!QDir(itemFolder).exists())
            itemFolder = steamCmdDir.filePath(itemPath);

        QStringList candidateFiles;
        QDirIterator it(itemFolder, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
            candidateFiles.append(it.next());

        if (!candidateFiles.isEmpty()) {
            bool copied = false;
            const QDir source(itemFolder);
            QDir().mkpath(destinationPath);
            for (const QString& srcPath : candidateFiles) {
                const QString destFilePath = QDir(destinationPath).filePath(source.relativeFilePath(srcPath));
                QDir().mkpath(QFileInfo(destFilePath).absolutePath());
                QFile::remove(destFilePath);
                if (QFile::copy(srcPath, destFilePath)) {
                    copied = true;
                }
            }

            if (copied) {
                QMetaObject::invokeMethod(this, [this, destinationPath]() {
                    emit downloadFinished(true, destinationPath, QString());
                });
                return;
            }
        }

        QMetaObject::invokeMethod(this, [this, destinationPath]() {
            emit downloadFinished(false, destinationPath, QStringLiteral("SteamCMD completed, but no downloaded Workshop files were found."));
        });
    });

    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void SteamWorkshopDownloader::cancelDownload()
{
}
