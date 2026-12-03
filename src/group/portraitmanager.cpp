// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "portraitmanager.h"

#include "../configuration/configuration.h"
#include "../display/Filenames.h"
#include "../media/MediaLibrary.h"
#include "PortraitKey.h"

#include <algorithm>

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QPixmapCache>
#include <QSaveFile>
#include <QSet>

void PortraitManager::setOverride(const bool bearForm,
                                  const QString &displayName,
                                  const QString &portraitName)
{
    // persisted immediately, like HotkeyManager, since config is otherwise only saved on exit
    GroupConfig &group = bearForm ? setConfig().bearPortraits : setConfig().portraits;
    QVariantMap data = group.data();
    data[portraitOverrideKey(displayName)] = portraitName;
    group.setData(std::move(data));
    getConfig().write();
}

PortraitManager::PortraitManager(MediaLibrary &library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
    m_atlas.setFallback(QImage(QStringLiteral(":/pixmaps/char-room-sel.png")));
    // any change to the saved choices (from anywhere) refreshes every view
    setConfig().portraits.registerChangeCallback(m_configLifetime, [this]() { onChoicesChanged(); });
    setConfig().bearPortraits.registerChangeCallback(m_configLifetime,
                                                     [this]() { onChoicesChanged(); });
    m_seenDefaultBearPortrait = getConfig().groupManager.defaultBearPortrait;
    connect(&m_library,
            &MediaLibrary::sig_imagesChanged,
            this,
            &PortraitManager::rebuildAvailableFiles);
    rebuildAvailableFiles();
}

PortraitManager::~PortraitManager() = default;

void PortraitManager::slot_resourcesDirectoryChanged()
{
    m_library.rescan();
    rebuildAvailableFiles();
}

PortraitImportResultEnum PortraitManager::importPortraitImage(const QString &sourcePath,
                                                              const bool replaceExisting,
                                                              QString &portraitName,
                                                              QString &errorMessage)
{
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile()) {
        errorMessage = tr("The selected image file could not be found.");
        return PortraitImportResultEnum::FAILED;
    }

    const QString resourcesDirectory = getConfig().canvas.resourcesDirectory;
    if (resourcesDirectory.isEmpty()) {
        errorMessage = tr("No resource directory has been configured.");
        return PortraitImportResultEnum::FAILED;
    }

    const QString portraitsDirectory = QDir(resourcesDirectory).filePath(QStringLiteral("portraits"));
    if (!QDir().mkpath(portraitsDirectory)) {
        errorMessage = tr("The portraits folder could not be created:\n%1").arg(portraitsDirectory);
        return PortraitImportResultEnum::FAILED;
    }

    const QString destinationPath = QDir(portraitsDirectory).filePath(sourceInfo.fileName());
    const QFileInfo destinationInfo(destinationPath);
    portraitName = sourceInfo.completeBaseName();

    if (sourceInfo.canonicalFilePath() == destinationInfo.canonicalFilePath()) {
        m_library.rescan();
        rebuildAvailableFiles();
        return PortraitImportResultEnum::IMPORTED;
    }

    if (destinationInfo.exists() && !replaceExisting) {
        return PortraitImportResultEnum::ALREADY_EXISTS;
    }

    const auto existingPortrait = m_availableFiles.constFind(normalizePortraitName(portraitName));
    if (existingPortrait != m_availableFiles.cend()) {
        const QFileInfo existingInfo(existingPortrait.value());
        const QString existingPath = existingInfo.absoluteFilePath();
        const QString relativePath = QDir(portraitsDirectory).relativeFilePath(existingPath);
        const bool existingIsUserPortrait = relativePath != QStringLiteral("..")
                                            && !relativePath.startsWith(QStringLiteral("../"))
                                            && !QDir::isAbsolutePath(relativePath);
        if (existingIsUserPortrait
            && existingInfo.fileName().compare(sourceInfo.fileName(), Qt::CaseInsensitive) != 0) {
            errorMessage
                = tr("A portrait with the same selectable name already exists as %1. Rename the new "
                     "image or remove the existing file before importing it.")
                      .arg(existingInfo.fileName());
            return PortraitImportResultEnum::FAILED;
        }
    }

    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QIODevice::ReadOnly)) {
        errorMessage = tr("The selected image could not be read:\n%1").arg(sourceFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    QSaveFile destinationFile(destinationPath);
    if (!destinationFile.open(QIODevice::WriteOnly)) {
        errorMessage = tr("The image could not be saved to:\n%1\n%2")
                           .arg(destinationPath, destinationFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    while (!sourceFile.atEnd()) {
        const QByteArray chunk = sourceFile.read(64 * 1024);
        if (chunk.isEmpty()) {
            if (sourceFile.error() != QFileDevice::NoError) {
                errorMessage = tr("The selected image could not be read:\n%1")
                                   .arg(sourceFile.errorString());
                destinationFile.cancelWriting();
                return PortraitImportResultEnum::FAILED;
            }
            break;
        }
        if (destinationFile.write(chunk) != chunk.size()) {
            errorMessage = tr("The image could not be saved to:\n%1\n%2")
                               .arg(destinationPath, destinationFile.errorString());
            destinationFile.cancelWriting();
            return PortraitImportResultEnum::FAILED;
        }
    }

    if (!destinationFile.commit()) {
        errorMessage = tr("The image could not be saved to:\n%1\n%2")
                           .arg(destinationPath, destinationFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    m_library.rescan();
    rebuildAvailableFiles();
    return PortraitImportResultEnum::IMPORTED;
}

void PortraitManager::rebuildAvailableFiles()
{
    for (const QString &path : m_availableFiles) {
        QPixmapCache::remove(path);
    }
    m_scaledCache.clear();
    m_warnedMissing.clear();
    m_availableFiles.clear();

    // The library has already applied its priorities (user resources over sideloaded assets
    // over built-in) for identical names, but names that only match after normalization
    // ("Bob.png" vs "bob.jpg") still need a deterministic winner: the same priority order,
    // then the path.
    const QString resourcesDir = getConfig().canvas.resourcesDirectory;
    const QString assetsDir = getAssetsPath();
    const auto rank = [&](const QString &path) {
        if (!resourcesDir.isEmpty() && path.startsWith(resourcesDir)) {
            return 0;
        }
        if (!path.startsWith(QLatin1String(":/")) && path.startsWith(assetsDir)) {
            return 1;
        }
        return 2;
    };

    QList<QString> paths = m_library.listImages(QStringLiteral("portraits")).values();
    std::sort(paths.begin(), paths.end(), [&](const QString &a, const QString &b) {
        const int ra = rank(a);
        const int rb = rank(b);
        return ra != rb ? ra < rb : a < b;
    });
    for (const QString &path : paths) {
        // wasm lists remote URLs, which can't be decoded from a path yet
        if (path.contains(QLatin1String("://"))) {
            continue;
        }
        const QString key = normalizePortraitName(QFileInfo(path).completeBaseName());
        if (key.isEmpty()) {
            continue;
        }
        if (const auto it = m_availableFiles.constFind(key); it != m_availableFiles.constEnd()) {
            qWarning() << "PortraitManager: ignoring" << path << "because" << it.value()
                       << "has the same portrait name" << key;
            continue;
        }
        m_availableFiles.insert(key, path);
    }

    // the old slots refer to paths that may no longer exist, so don't let them take layers
    m_atlas.reset();
    m_slotCache.clear();
    emit sig_portraitsChanged();
}

QPixmap PortraitManager::loadFile(const QString &path)
{
    QPixmap pix;
    if (QPixmapCache::find(path, &pix)) {
        return pix;
    }
    if (pix.load(path)) {
        QPixmapCache::insert(path, pix);
        return pix;
    }
    qWarning() << "PortraitManager: failed to load image from path:" << path;
    return {};
}

PortraitChoice PortraitManager::resolve(const QString &displayName, const bool bearForm)
{
    checkDefaultBearPortrait();
    const auto &config = getConfig();
    const PortraitLookupData data{config.portraits.data(),
                                  config.bearPortraits.data(),
                                  config.groupManager.defaultBearPortrait,
                                  m_availableFiles};
    const PortraitChoice choice = resolvePortrait(data, displayName, bearForm);

    if (choice.missing && !m_warnedMissing.contains(displayName)) {
        // only once per name until the next rescan, since this is called every frame
        m_warnedMissing.insert(displayName);
        qInfo() << "PortraitManager: no portrait found for" << displayName;
    }
    return choice;
}

QPixmap PortraitManager::getPortrait(const QString &displayName, const bool bearForm)
{
    if (m_fallbackPixmap.isNull()) {
        m_fallbackPixmap.load(":/pixmaps/char-room-sel.png");
    }

    const PortraitChoice choice = resolve(displayName, bearForm);
    if (!choice.path.isEmpty()) {
        if (QPixmap pix = loadFile(choice.path); !pix.isNull()) {
            return pix;
        }
    }
    return m_fallbackPixmap;
}

uint32_t PortraitManager::getSlot(const QString &displayName, const bool bearForm)
{
    checkDefaultBearPortrait();
    const QString cacheKey
        = QStringLiteral("%1:%2").arg(bearForm ? 1 : 0).arg(portraitOverrideKey(displayName));
    if (const auto it = m_slotCache.constFind(cacheKey); it != m_slotCache.constEnd()) {
        return it.value();
    }
    const uint32_t slot = m_atlas.slotFor(resolve(displayName, bearForm).path);
    m_slotCache.insert(cacheKey, slot);
    return slot;
}

QPixmap PortraitManager::getScaledPortrait(const QString &displayName,
                                           const bool bearForm,
                                           const int size,
                                           const qreal devicePixelRatio)
{
    checkDefaultBearPortrait();
    const QString cacheKey = QStringLiteral("%1:%2:%3:%4")
                                 .arg(bearForm ? 1 : 0)
                                 .arg(size)
                                 .arg(qRound(devicePixelRatio * 100.0))
                                 .arg(portraitOverrideKey(displayName));
    if (const auto it = m_scaledCache.constFind(cacheKey); it != m_scaledCache.constEnd()) {
        return it.value();
    }
    QPixmap scaled = getPortrait(displayName, bearForm);
    if (!scaled.isNull() && size > 0) {
        // scale to physical pixels so HiDPI screens stay sharp
        const int physical = qRound(size * devicePixelRatio);
        scaled = scaled.scaled(physical, physical, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(devicePixelRatio);
    }
    m_scaledCache.insert(cacheKey, scaled);
    return scaled;
}

void PortraitManager::onChoicesChanged()
{
    m_scaledCache.clear();
    m_atlas.invalidateAll();
    m_slotCache.clear();
    emit sig_portraitsChanged();
}

void PortraitManager::checkDefaultBearPortrait()
{
    const QString &current = getConfig().groupManager.defaultBearPortrait;
    if (current == m_seenDefaultBearPortrait) {
        return;
    }
    m_seenDefaultBearPortrait = current;
    m_scaledCache.clear();
    m_atlas.invalidateAll();
    m_slotCache.clear();
    // callers may be in the middle of painting, so let the views know afterwards
    QMetaObject::invokeMethod(this, &PortraitManager::sig_portraitsChanged, Qt::QueuedConnection);
}

void PortraitManager::setDefaultBearPortrait(const QString &portraitName)
{
    setConfig().groupManager.defaultBearPortrait = portraitName;
    m_seenDefaultBearPortrait = portraitName;
    getConfig().write();
    onChoicesChanged();
}
