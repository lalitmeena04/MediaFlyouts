#include "UpdateChecker.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>
#include <QUrl>

#include "Logging.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Services.Store.h>
#endif

namespace {
constexpr char kReleasesApi[] = "https://api.github.com/repos/lalitmeena04/MediaFlyouts-Releases/releases/latest";
constexpr char kReleaseTagApi[] = "https://api.github.com/repos/lalitmeena04/MediaFlyouts-Releases/releases/tags/";
constexpr char kReleasesPage[] = "https://github.com/lalitmeena04/MediaFlyouts-Releases/releases/latest";
constexpr char kUserAgent[] = "MediaFlyouts";
#ifdef Q_OS_WIN
QString hresultText(const winrt::hresult_error& error) {
    return QStringLiteral("0x%1: %2")
        .arg(static_cast<unsigned long>(error.code()), 8, 16, QLatin1Char('0'))
        .arg(QString::fromWCharArray(error.message().c_str()));
}
#endif
} // namespace

UpdateChecker::UpdateChecker(QObject* parent)
    : QObject(parent), m_net(new QNetworkAccessManager(this)), m_installKind(mf::detectInstallKind()) {
    TRC_INFO("update: install kind = {}", mf::installKindId(m_installKind).toStdString());
}

bool UpdateChecker::isNewerVersion(const QString& current, const QString& latest) {
    // Compare numeric core only. Dev builds have build-number suffix.
    const QStringList pa = QString(current).remove('v').section('-', 0, 0).split('.');
    const QStringList pb = QString(latest).remove('v').section('-', 0, 0).split('.');
    const int n = qMax(pa.size(), pb.size());
    for(int i = 0; i < n; ++i) {
        const int va = i < pa.size() ? pa[i].toInt() : 0;
        const int vb = i < pb.size() ? pb[i].toInt() : 0;
        if(vb != va)
            return vb > va;
    }
    return false;
}

bool UpdateChecker::isUpdateAvailableForInstall(mf::InstallKind kind, bool storeUpdateLive, const QString& current,
                                                const QString& latest) {
    if(kind == mf::InstallKind::Store && !storeUpdateLive)
        return false;
    return isNewerVersion(current, latest);
}

QString UpdateChecker::storeReleaseTag(const QString& current, quint16 major, quint16 minor, quint16 build,
                                       quint16 revision) {
    if(revision != 0)
        return {};
    const QString tag = QStringLiteral("v%1.%2.%3").arg(major).arg(minor).arg(build);
    return isNewerVersion(current, tag) ? tag : QString();
}

QString UpdateChecker::storeReleaseTagFromVersion(const QString& storeVersion) {
    QStringList components = storeVersion.trimmed().split(QLatin1Char('.'));
    if(components.size() == 3)
        components.append(QStringLiteral("0"));
    if(components.size() != 4)
        return {};

    quint16 version[4]{};
    for(int i = 0; i < 4; ++i) {
        bool ok = false;
        version[i] = components[i].toUShort(&ok);
        if(!ok)
            return {};
    }
    if(version[3] != 0)
        return {};
    return QStringLiteral("v%1.%2.%3").arg(version[0]).arg(version[1]).arg(version[2]);
}

QString UpdateChecker::status() const {
    return m_status;
}
QString UpdateChecker::currentVersion() const {
    return m_current;
}
QString UpdateChecker::latestVersion() const {
    return m_latest;
}
QString UpdateChecker::releaseNotes() const {
    return m_releaseNotes;
}
bool UpdateChecker::updateAvailable() const {
    return m_available;
}
bool UpdateChecker::checking() const {
    return m_checking;
}

QString UpdateChecker::releaseUrl() const {
    return isTrustedReleaseUrl(m_releaseUrl) ? m_releaseUrl : releasesPageUrl();
}
bool UpdateChecker::installerAvailable() const {
    return m_available && m_asset.valid() && selfUpdateAllowed(m_installKind);
}
mf::InstallKind UpdateChecker::installKind() const {
    return m_installKind;
}
void UpdateChecker::setInstallKind(mf::InstallKind kind) {
    if(m_installKind == kind)
        return;
    m_installKind = kind;
    emit installKindChanged();
    emit changed();
}
QString UpdateChecker::installKindId() const {
    return mf::installKindId(m_installKind);
}
QString UpdateChecker::installKindLabel() const {
    return mf::installKindLabel(m_installKind);
}
bool UpdateChecker::selfUpdateAllowed(mf::InstallKind kind) {
    return kind == mf::InstallKind::Installer;
}
bool UpdateChecker::downloading() const {
    return m_downloading;
}
qreal UpdateChecker::downloadProgress() const {
    return m_progress;
}
bool UpdateChecker::downloaded() const {
    return m_downloaded;
}
QString UpdateChecker::downloadError() const {
    return m_downloadError;
}
QString UpdateChecker::downloadedFile() const {
    return m_downloadedFile;
}
UpdateChecker::InstallerAsset UpdateChecker::installerAsset() const {
    return m_asset;
}

QString UpdateChecker::releasesApiUrl() {
    return QString::fromLatin1(kReleasesApi);
}

QString UpdateChecker::releaseApiUrlForTag(const QString& tag) {
    return QString::fromLatin1(kReleaseTagApi) + QString::fromLatin1(QUrl::toPercentEncoding(tag));
}

QString UpdateChecker::releasesPageUrl() {
    return QString::fromLatin1(kReleasesPage);
}

bool UpdateChecker::isTrustedReleaseUrl(const QString& url) {
    const QUrl parsed(url);
    return parsed.scheme() == QLatin1String("https") && parsed.host() == QLatin1String("github.com");
}

bool UpdateChecker::isInstallerName(const QString& name) {
    static const QRegularExpression pattern(QStringLiteral(R"(^[A-Za-z0-9._-]+-setup\.exe$)"),
                                            QRegularExpression::CaseInsensitiveOption);
    return pattern.match(name).hasMatch();
}

QString UpdateChecker::sha256FromDigest(const QString& digest) {
    const QLatin1String prefix("sha256:");
    if(!digest.startsWith(prefix, Qt::CaseInsensitive))
        return {};
    const QString hex = digest.mid(prefix.size()).trimmed().toLower();
    static const QRegularExpression hex64(QStringLiteral("^[0-9a-f]{64}$"));
    return hex64.match(hex).hasMatch() ? hex : QString();
}

UpdateChecker::InstallerAsset UpdateChecker::pickInstallerAsset(const QJsonArray& assets) {
    for(const QJsonValue& value : assets) {
        const QJsonObject obj = value.toObject();
        const QString name = obj.value(QStringLiteral("name")).toString();
        const QString url = obj.value(QStringLiteral("browser_download_url")).toString();
        if(!isInstallerName(name) || !isTrustedReleaseUrl(url))
            continue;
        InstallerAsset asset;
        asset.name = name;
        asset.url = url;
        asset.size = obj.value(QStringLiteral("size")).toInteger(-1);
        asset.sha256 = sha256FromDigest(obj.value(QStringLiteral("digest")).toString());
        return asset;
    }
    return {};
}

QString UpdateChecker::releaseNotesFromRelease(const QJsonObject& release) {
    QStringList lines = release.value(QStringLiteral("body")).toString().replace(QStringLiteral("\r\n"),
                                                                                  QStringLiteral("\n"))
                            .split(QLatin1Char('\n'));
    static const QRegularExpression heading(QStringLiteral(R"(^(#{1,6})\s+.+?\s*#*\s*$)"));
    static const QRegularExpression downloadsHeading(QStringLiteral(R"(^(#{1,6})\s+Downloads\s*#*\s*$)"),
                                                      QRegularExpression::CaseInsensitiveOption);
    for(int i = 0; i < lines.size();) {
        const QRegularExpressionMatch downloads = downloadsHeading.match(lines.at(i).trimmed());
        if(!downloads.hasMatch()) {
            ++i;
            continue;
        }

        const int level = downloads.captured(1).size();
        int end = i + 1;
        for(; end < lines.size(); ++end) {
            const QRegularExpressionMatch next = heading.match(lines.at(end).trimmed());
            if(next.hasMatch() && next.captured(1).size() <= level)
                break;
        }
        lines.remove(i, end - i);
    }
    return lines.join(QLatin1Char('\n')).trimmed();
}

bool UpdateChecker::matchesAsset(const InstallerAsset& asset, qint64 size, const QString& sha256) {
    if(size <= 0)
        return false;
    if(asset.size >= 0 && size != asset.size)
        return false;
    if(!asset.sha256.isEmpty())
        return sha256.compare(asset.sha256, Qt::CaseInsensitive) == 0;
    return true;
}

QString UpdateChecker::downloadDir() {
    return QStandardPaths::writableLocation(QStandardPaths::TempLocation);
}

QString UpdateChecker::fileSha256(const QString& path) {
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if(!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool UpdateChecker::isDownloadedInstaller(const QString& path, const InstallerAsset& asset, const QString& dir) {
    if(path.isEmpty() || !asset.valid() || !isInstallerName(asset.name))
        return false;
    const QFileInfo info(path);
    if(!info.isFile() || info.isSymLink() || info.fileName() != asset.name)
        return false;
    // Canonical paths resolve links and casing. The folder must be ours.
    const QString haveDir = QFileInfo(info.absolutePath()).canonicalFilePath();
    const QString wantDir = QFileInfo(dir).canonicalFilePath();
    if(haveDir.isEmpty() || haveDir != wantDir)
        return false;
    // Hash again. The file may have been swapped since the download.
    const QString sha256 = asset.sha256.isEmpty() ? QString() : fileSha256(path);
    return matchesAsset(asset, info.size(), sha256);
}

bool UpdateChecker::launchElevated(const QString& path) {
    const QFileInfo target(path);
    if(path.isEmpty() || !target.isAbsolute() || !target.isFile() || target.isSymLink())
        return false;
#ifdef Q_OS_WIN
    const std::wstring file = QDir::toNativeSeparators(path).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    // NO_UI hides shell error boxes. The UAC prompt still shows.
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"runas";
    info.lpFile = file.c_str();
    info.nShow = SW_SHOWNORMAL;
    if(ShellExecuteExW(&info))
        return true;
    TRC_WARN("update: ShellExecuteEx failed: {}", GetLastError());
    return false;
#else
    return false;
#endif
}

void UpdateChecker::openReleasePage() {
    QDesktopServices::openUrl(QUrl(releaseUrl()));
}

void UpdateChecker::openStorePage() {
    QDesktopServices::openUrl(QUrl(mf::storeUpdatesUrl()));
}

void UpdateChecker::notifyUpdate() {
    if(m_available)
        emit updateFound(m_latest);
}

void UpdateChecker::resetDownload() {
    m_downloading = false;
    m_downloaded = false;
    m_writeFailed = false;
    m_progress = 0;
    m_downloadError.clear();
    m_downloadedFile.clear();
}

void UpdateChecker::failDownload(const QString& message) {
    TRC_WARN("update: download failed: {}", message.toStdString());
    if(m_file.isOpen())
        m_file.close();
    if(!m_file.fileName().isEmpty())
        m_file.remove();
    resetDownload();
    m_downloadError = message;
    emit downloadChanged();
}

void UpdateChecker::download() {
    if(m_downloading || !installerAvailable())
        return;

    const QString dir = downloadDir();
    if(dir.isEmpty()) {
        failDownload(tr("Couldn't find a folder for the download."));
        return;
    }
    m_file.setFileName(QDir(dir).filePath(m_asset.name));
    if(!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        failDownload(tr("Couldn't create the download file."));
        return;
    }
    m_hash.reset();
    resetDownload();
    m_downloading = true;
    emit downloadChanged();
    TRC_INFO("update: downloading {} -> {}", m_asset.name.toStdString(), m_file.fileName().toStdString());

    QNetworkRequest request{QUrl(m_asset.url)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    m_reply = m_net->get(request);
    connect(m_reply, &QNetworkReply::readyRead, this, [this] {
        // Abort ends in finishDownload, which reports the write error.
        if(!storeChunk(m_reply->readAll()))
            m_reply->abort();
    });
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        const qint64 size = total > 0 ? total : m_asset.size;
        m_progress = size > 0 ? qBound<qreal>(0, qreal(received) / qreal(size), 1) : 0;
        emit downloadChanged();
    });
    connect(m_reply, &QNetworkReply::finished, this, &UpdateChecker::finishDownload);
}

bool UpdateChecker::storeChunk(const QByteArray& chunk) {
    if(m_writeFailed || chunk.isEmpty())
        return !m_writeFailed;
    m_hash.addData(chunk);
    if(m_file.write(chunk) == chunk.size())
        return true;
    TRC_WARN("update: write failed: {}", m_file.errorString().toStdString());
    m_writeFailed = true;
    return false;
}

void UpdateChecker::finishDownload() {
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();

    storeChunk(reply->readAll());
    const bool flushed = m_file.flush();
    m_file.close();

    if(m_writeFailed || !flushed) {
        failDownload(tr("Couldn't write the download file."));
        return;
    }
    if(reply->error() == QNetworkReply::OperationCanceledError) {
        TRC_INFO("update: download cancelled");
        m_file.remove();
        resetDownload();
        emit downloadChanged();
        return;
    }
    if(reply->error() != QNetworkReply::NoError) {
        TRC_WARN("update: network error: {}", reply->errorString().toStdString());
        failDownload(tr("Download failed. Check your connection and try again."));
        return;
    }
    const QString sha256 = QString::fromLatin1(m_hash.result().toHex());
    if(!matchesAsset(m_asset, m_file.size(), sha256)) {
        failDownload(tr("The download didn't match the release. Try again."));
        return;
    }

    m_downloading = false;
    m_downloaded = true;
    m_progress = 1;
    m_downloadedFile = m_file.fileName();
    TRC_INFO("update: download verified, {} bytes", m_file.size());
    emit downloadChanged();
}

void UpdateChecker::cancelDownload() {
    if(m_reply)
        m_reply->abort();
}

void UpdateChecker::install() {
    if(!m_downloaded || m_downloadedFile.isEmpty())
        return;
    // The file can vanish between download and install. Never run anything else.
    if(!isDownloadedInstaller(m_downloadedFile, m_asset, downloadDir())) {
        failDownload(tr("The downloaded installer is missing or changed. Download it again."));
        return;
    }
    // The setup installs for all users, so it needs elevation.
    if(!launchElevated(m_downloadedFile)) {
        TRC_WARN("update: installer failed to start: {}", m_downloadedFile.toStdString());
        m_downloadError = QStringLiteral("Couldn't start the installer. Allow it when Windows asks for permission.");
        emit downloadChanged();
        return;
    }
    TRC_INFO("update: installer started, quitting");
    emit installStarted();
}

void UpdateChecker::check() {
    if(m_checking)
        return;
    m_checking = true;
    m_status = tr("Checking for updates…");
    emit changed();

    if(m_installKind == mf::InstallKind::Store) {
        TRC_INFO("update: checking Microsoft Store availability before GitHub release lookup");
        checkStoreRelease();
        return;
    }
    checkRelease(releasesApiUrl());
}

void UpdateChecker::checkStoreRelease() {
#ifdef Q_OS_WIN
    const QString simulatedVersion = qEnvironmentVariable("MEDIAFLYOUTS_DEV_STORE_UPDATE_VERSION").trimmed();
    if(!simulatedVersion.isEmpty()) {
        if(simulatedVersion.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0) {
            TRC_INFO("update: no Store app update is available (simulated)");
            finishStoreCheck(tr("You're on the latest version."));
            return;
        }

        const QString tag = storeReleaseTagFromVersion(simulatedVersion);
        if(tag.isEmpty()) {
            TRC_WARN("update: invalid simulated Store version: {}", simulatedVersion.toStdString());
            finishStoreCheck(tr("Couldn't check for updates right now."));
            return;
        }

        if(!isNewerVersion(m_current, tag)) {
            TRC_INFO("update: simulated Store offer {} is not newer than installed {}; skipping GitHub",
                     tag.toStdString(), m_current.toStdString());
            finishStoreCheck(tr("You're on the latest version."));
            return;
        }

        TRC_INFO("update: simulated Store offers {}; querying GitHub tag {} (not latest)",
                 simulatedVersion.toStdString(), tag.toStdString());
        checkRelease(releaseApiUrlForTag(tag), tag);
        return;
    }

    TRC_INFO("update: querying Microsoft Store for an available app package update");
    QString familyName;
    try {
        const auto currentPackage = winrt::Windows::ApplicationModel::Package::Current();
        familyName = QString::fromWCharArray(currentPackage.Id().FamilyName().c_str());
    } catch(const winrt::hresult_error& e) {
        TRC_WARN("update: couldn't identify Store package: {}", hresultText(e).toStdString());
        finishStoreCheck(tr("Couldn't check for updates right now."));
        return;
    }

    const QString current = m_current;
    const QPointer<UpdateChecker> self(this);
    try {
        const auto operation =
            winrt::Windows::Services::Store::StoreContext::GetDefault().GetAppAndOptionalStorePackageUpdatesAsync();
        operation.Completed([self, familyName, current](const auto& asyncOperation,
                                                        winrt::Windows::Foundation::AsyncStatus status) {
            QString tag;
            QString error;
            QString offeredVersion;
            if(status != winrt::Windows::Foundation::AsyncStatus::Completed) {
                error = QStringLiteral("Store update request ended with status %1").arg(static_cast<int>(status));
            } else {
                try {
                    for(const auto& update : asyncOperation.GetResults()) {
                        const auto package = update.Package();
                        const auto packageId = package.Id();
                        if(QString::fromWCharArray(packageId.FamilyName().c_str()) != familyName)
                            continue;

                        const auto version = packageId.Version();
                        offeredVersion = QStringLiteral("%1.%2.%3.%4")
                                             .arg(version.Major)
                                             .arg(version.Minor)
                                             .arg(version.Build)
                                             .arg(version.Revision);
                        tag = UpdateChecker::storeReleaseTag(current, version.Major, version.Minor, version.Build,
                                                             version.Revision);
                        const QString versionTag =
                            QStringLiteral("v%1.%2.%3").arg(version.Major).arg(version.Minor).arg(version.Build);
                        if(tag.isEmpty() && (version.Revision != 0 || isNewerVersion(current, versionTag))) {
                            error = QStringLiteral("Store returned a package version without a matching stable release: "
                                                   "%1.%2.%3.%4")
                                        .arg(version.Major)
                                        .arg(version.Minor)
                                        .arg(version.Build)
                                        .arg(version.Revision);
                        }
                        break;
                    }
                } catch(const winrt::hresult_error& e) {
                    error = hresultText(e);
                }
            }

            if(!self)
                return;
            const bool queued = QMetaObject::invokeMethod(
                self.data(),
                [self, tag, error, offeredVersion, current] {
                    if(!self)
                        return;
                    if(!error.isEmpty()) {
                        TRC_WARN("update: Store update check failed: {}", error.toStdString());
                        self->finishStoreCheck(self->tr("Couldn't check for updates right now."));
                    } else if(tag.isEmpty()) {
                        if(offeredVersion.isEmpty()) {
                            TRC_INFO("update: Microsoft Store reports no app update; skipping GitHub");
                        } else {
                            TRC_INFO("update: Store offer {} is not newer than installed {}; skipping GitHub",
                                     offeredVersion.toStdString(), current.toStdString());
                        }
                        self->finishStoreCheck(self->tr("You're on the latest version."));
                    } else {
                        TRC_INFO("update: Store offers {}; querying GitHub tag {} (not latest)",
                                 offeredVersion.toStdString(), tag.toStdString());
                        self->checkRelease(UpdateChecker::releaseApiUrlForTag(tag), tag);
                    }
                },
                Qt::QueuedConnection);
            if(!queued)
                TRC_WARN("update: couldn't queue Store update result");
        });
    } catch(const winrt::hresult_error& e) {
        TRC_WARN("update: Store update check couldn't start: {}", hresultText(e).toStdString());
        finishStoreCheck(tr("Couldn't check for updates right now."));
    }
#else
    finishStoreCheck(tr("Couldn't check for updates right now."));
#endif
}

void UpdateChecker::checkRelease(const QString& apiUrl, const QString& requiredTag) {
    QNetworkRequest request{QUrl(apiUrl)};
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
    QNetworkReply* reply = m_net->get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, requiredTag] {
        reply->deleteLater();
        m_checking = false;

        if(reply->error() != QNetworkReply::NoError) {
            if(!requiredTag.isEmpty()) {
                TRC_WARN("update: GitHub check for Store-offered tag {} failed: {}", requiredTag.toStdString(),
                         reply->errorString().toStdString());
                finishStoreCheck(tr("Couldn't check for updates right now."));
                return;
            }
            TRC_WARN("update: latest GitHub release check failed: {}", reply->errorString().toStdString());
            m_status = tr("Couldn't check for updates right now.");
            emit changed();
            return;
        }

        const QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
        const QString tag = obj.value(QStringLiteral("tag_name")).toString();
        if(tag.isEmpty()) {
            TRC_WARN("update: release response had no tag_name");
            if(!requiredTag.isEmpty()) {
                finishStoreCheck(tr("Couldn't check for updates right now."));
                return;
            }
            m_status = tr("No releases found.");
            emit changed();
            return;
        }
        if(!requiredTag.isEmpty() && tag.compare(requiredTag, Qt::CaseInsensitive) != 0) {
            TRC_WARN("update: Store release tag mismatch: expected={} got={}", requiredTag.toStdString(),
                     tag.toStdString());
            finishStoreCheck(tr("Couldn't check for updates right now."));
            return;
        }

        m_latest = tag;
        m_releaseNotes = releaseNotesFromRelease(obj);
        // Only follow a GitHub link. Anything else falls back to the releases index.
        m_releaseUrl = obj.value(QStringLiteral("html_url")).toString();
        m_available =
            isUpdateAvailableForInstall(m_installKind, !requiredTag.isEmpty(), m_current, tag);
        m_status = m_available ? tr("Update available: %1").arg(tag)
                               : tr("You're on the latest version.");
        if(!m_downloading) {
            m_asset = pickInstallerAsset(obj.value(QStringLiteral("assets")).toArray());
            resetDownload();
            emit downloadChanged();
        }
        if(!requiredTag.isEmpty()) {
            TRC_INFO("update: checked Store-offered release={} current={} available={}", tag.toStdString(),
                     m_current.toStdString(), m_available);
        } else {
            TRC_INFO("update: checked latest GitHub release={} current={} available={} installer={}",
                     tag.toStdString(), m_current.toStdString(), m_available, m_asset.valid());
        }
        emit changed();
        if(m_available)
            emit updateFound(tag);
    });
}

void UpdateChecker::finishStoreCheck(const QString& status) {
    m_checking = false;
    m_available = false;
    m_latest.clear();
    m_releaseNotes.clear();
    m_releaseUrl.clear();
    m_status = status;
    if(!m_downloading) {
        m_asset = {};
        resetDownload();
        emit downloadChanged();
    }
    emit changed();
}
