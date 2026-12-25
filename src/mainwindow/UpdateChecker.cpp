// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "UpdateChecker.h"

#include "../configuration/configuration.h"
#include "../global/ConfigConsts-Computed.h"
#include "../global/RAII.h"
#include "../global/Version.h"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSysInfo>

namespace { // anonymous

NODISCARD const char *getArchitectureRegexPattern()
{
    // See Qt documentation for expected keys
    static const std::array<std::pair<const char *, const char *>, 4> archPatterns = {
        {{"arm64", "(arm64|aarch64)"},
         {"x86_64", "(x86_64|amd64|x64)"},
         {"i386", "(i386|x86(?!_64))"},
         {"arm", "(arm(?!64)|armhf)"}}};

    static auto findPattern = [](const QString &arch) -> const char * {
        const auto it = std::find_if(archPatterns.begin(),
                                     archPatterns.end(),
                                     [&arch](const auto &pair) {
                                         return mmqt::toStdStringUtf8(arch) == pair.first;
                                     });
        return (it != archPatterns.end()) ? it->second : nullptr;
    };

    if (auto pattern = findPattern(QSysInfo::currentCpuArchitecture())) {
        return pattern;
    }
    if (auto fallback = findPattern(QSysInfo::buildCpuArchitecture())) {
        return fallback;
    }
    abort();
}

NODISCARD QString getLocalCommitHash()
{
    static const QRegularExpression hashRegex(R"(-g([0-9a-fA-F]+)$)");
    const auto match = hashRegex.match(QString::fromUtf8(getMMapperVersion()));
    return match.hasMatch() ? match.captured(1) : QString{};
}

} // namespace

CompareVersion::CompareVersion(const QString &versionStr) noexcept
{
    static const QRegularExpression versionRx(R"(v?(\d+)\.(\d+)\.(\d+))");
    auto result = versionRx.match(versionStr);
    if (result.hasMatch()) {
        m_parts[0] = result.captured(1).toInt();
        m_parts[1] = result.captured(2).toInt();
        m_parts[2] = result.captured(3).toInt();
    }
}

bool CompareVersion::operator>(const CompareVersion &other) const
{
    for (size_t i = 0; i < m_parts.size(); ++i) {
        auto myPart = m_parts.at(i);
        auto otherPart = other.m_parts.at(i);
        if (myPart == otherPart) {
            continue;
        }
        if (myPart > otherPart) {
            return true;
        }
        break;
    }
    return false;
}

bool CompareVersion::operator==(const CompareVersion &other) const
{
    return m_parts == other.m_parts;
}

QString CompareVersion::toQString() const
{
    const auto &parts = m_parts;
    return QString("%1.%2.%3").arg(parts.at(0)).arg(parts.at(1)).arg(parts.at(2));
}

UpdateChecker::UpdateChecker(QObject *const parent)
    : QObject(parent)
{
    connect(&m_manager, &QNetworkAccessManager::finished, this, &UpdateChecker::managerFinished);
}

void UpdateChecker::check()
{
    setUpdateStatus(tr("Checking for new version..."), false, false);

    if (!isMMapperBeta()) {
        sendRequest("releases/latest");
        return;
    }

    const QString localCommitHash = getLocalCommitHash();
    if (localCommitHash.isEmpty()) {
        requestBetaRelease();
        return;
    }
    // Only the status is needed; the list of changed files is omitted after the first page.
    sendRequest(QString("compare/%1...beta?per_page=1&page=2").arg(localCommitHash));
}

void UpdateChecker::requestBetaRelease()
{
    sendRequest("releases/tags/beta");
}

void UpdateChecker::sendRequest(const QString &path)
{
    QNetworkRequest request(QUrl("https://api.github.com/repos/mume/mmapper/" + path));
    request.setHeader(QNetworkRequest::ServerHeader, "application/json");
    m_manager.get(request);
}

std::optional<QString> UpdateChecker::getReasonNotToUpgrade(const QString &betaStatus)
{
    if (betaStatus == "ahead") {
        return std::nullopt;
    }
    if (betaStatus == "identical") {
        return tr("You are on the latest beta!");
    }
    if (betaStatus == "behind") {
        return tr("Your build is newer than the latest beta.");
    }
    if (betaStatus == "diverged") {
        return tr("Your build has changes that are not in the latest beta.");
    }
    return tr("Could not compare your build to the latest beta.");
}

bool UpdateChecker::upgrade()
{
    if (m_downloadUrl.isEmpty()) {
        return false;
    }
    return QDesktopServices::openUrl(m_downloadUrl);
}

void UpdateChecker::setUpdateStatus(const QString &message,
                                    bool enableUpgradeButton,
                                    bool showDialog)
{
    m_statusText = message;
    emit sig_statusTextChanged();
    m_upgradeAvailable = enableUpgradeButton;
    emit sig_upgradeAvailableChanged();
    if (showDialog) {
        emit sig_showDialog();
    }
}

QString UpdateChecker::findDownloadUrlForRelease(const QJsonObject &releaseObject) const
{
    // Compile architecture-specific regex
    static const auto archRegex = QRegularExpression(getArchitectureRegexPattern(),
                                                     QRegularExpression::CaseInsensitiveOption);

    auto assets = releaseObject.value("assets").toArray();
    for (const QJsonValueRef item : assets) {
        const auto asset = item.toObject();
        const QString name = asset.value("name").toString();
        const QString url = asset.value("browser_download_url").toString();

        if (name.isEmpty() || url.isEmpty()) {
            continue;
        }

        if (!name.contains(archRegex)) {
            continue;
        }

        switch (CURRENT_PACKAGE) {
        case PackageEnum::Source:
            break;
        case PackageEnum::Deb:
            if (name.endsWith(".deb", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::Dmg:
            if (name.endsWith(".dmg", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::Nsis:
            if (name.endsWith(".exe", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::AppImage:
            if (name.endsWith(".AppImage", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::AppX:
            if (name.endsWith(".appx", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::Flatpak:
            if (name.endsWith(".flatpak", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::Snap:
            if (name.endsWith(".snap", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        case PackageEnum::Wasm:
            if (name.endsWith(".zip", Qt::CaseInsensitive)) {
                return url;
            }
            break;
        }
    }

    const QString fallbackUrl = releaseObject.value("html_url").toString();
    if (!fallbackUrl.isEmpty()) {
        return fallbackUrl;
    }

    return "https://github.com/MUME/MMapper/releases";
}

void UpdateChecker::managerFinished(QNetworkReply *reply)
{
    const RAIICallback deleteLaterRAII{[&reply]() { reply->deleteLater(); }};
    const bool isCompare = reply->request().url().path().contains("/compare/");
    if (isCompare && reply->error() == QNetworkReply::ContentNotFoundError) {
        // GitHub doesn't know this commit, so it's a local build.
        qInfo() << "Updater comparing: CURRENT=" << getLocalCommitHash() << "is unknown to GitHub";
        setUpdateStatus(tr("This is a local build, so it can't be compared to the latest beta."),
                        false,
                        false);
        return;
    }
    // REVISIT: Timeouts, errors, etc
    if (reply->error() != QNetworkReply::NoError) {
        qWarning() << reply->errorString();
        return;
    }
    const QString answer = reply->readAll();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(answer.toUtf8(), &error);
    if (doc.isNull()) {
        qWarning() << error.errorString();
        return;
    }
    if (!doc.isObject()) {
        qWarning() << answer;
        return;
    }
    const QJsonObject obj = doc.object();

    if (isCompare) {
        const QString status = obj.value("status").toString();
        qInfo() << "Updater comparing: CURRENT=" << getLocalCommitHash() << "BETA is" << status;
        if (const auto reason = getReasonNotToUpgrade(status)) {
            setUpdateStatus(reason.value(), false, false);
            return;
        }
        requestBetaRelease();
        return;
    }

    QString latestTag;
    if (!isMMapperBeta()) {
        if (!obj.contains("tag_name") || !obj["tag_name"].isString()) {
            qWarning() << "Release 'tag_name' is missing or not a string.";
            setUpdateStatus(tr("Could not determine release version details."), false, false);
            return;
        }
        latestTag = obj["tag_name"].toString();
        const QString currentVersion = QString::fromUtf8(getMMapperVersion());
        const CompareVersion latest(latestTag);
        static CompareVersion current(currentVersion);
        qInfo() << "Updater comparing: CURRENT=" << current << "LATEST=" << latest;
        if (current == latest) {
            setUpdateStatus(tr("You are up to date!"), false, false);
            return;
        } else if (current > latest) {
            setUpdateStatus(tr("No newer update available."), false, false);
            return;
        }
    }
    m_downloadUrl = findDownloadUrlForRelease(obj);
    setUpdateStatus(QString("A new %1version of MMapper is available!"
                            "\n"
                            "\n"
                            "Press 'Upgrade' to download %2!")
                        .arg(isMMapperBeta() ? "beta " : "", isMMapperBeta() ? "it" : latestTag),
                    true,
                    true);
}
