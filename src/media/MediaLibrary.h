#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <functional>
#include <vector>

#include <QFileSystemWatcher>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>

class NODISCARD_QOBJECT MediaLibrary final : public QObject
{
    Q_OBJECT

private:
    QFileSystemWatcher m_watcher;
    QMap<QString, QString> m_audioFiles;
    QMap<QString, QString> m_imageFiles;

    QStringList m_audioExtensions;
    QStringList m_imageExtensions;

    QNetworkAccessManager *m_network = nullptr;
    QSet<QString> m_pendingFetches;
    // fetchAssetShared(): callbacks waiting on each in-flight URL.
    QHash<QString, std::vector<std::function<void(QByteArray)>>> m_sharedFetches;

public:
    explicit MediaLibrary(QObject *parent = nullptr);

    NODISCARD QString findAudio(const QString &subDir, const QString &name) const;
    NODISCARD QString findImage(const QString &subDir, const QString &name) const;
    // Lets callers report "0 images found" hints without duplicating
    // scanDirectories()'s bookkeeping.
    NODISCARD int numImages() const { return static_cast<int>(m_imageFiles.size()); }

    // Sideloaded images listed by the asset manifest (WASM only; always false elsewhere).
    // relPath is relative to the assets directory, e.g. "pixmaps/spring/terrain-forest.png".
    NODISCARD bool hasAsset(const QString &relPath) const;
    NODISCARD QString listedUrl(const QString &relPath) const;
    NODISCARD bool hasAssetsUnder(const QString &relDirPrefix) const;
    // Fetches an asset's bytes. Unlike fetchAsync(), concurrent requests for the same asset
    // all get the result (so a restarted load can't be starved by a superseded one), and the
    // callback always runs: with empty bytes if the asset is unlisted or the download failed.
    void fetchAssetShared(const QString &relPath, std::function<void(QByteArray)> callback);

    void fetchAsync(const QString &path, std::function<void(const QByteArray &)> callback);

signals:
    void sig_mediaChanged();

private:
    void scanDirectories();
    void scanPath(const QString &path, const QString &rootPath);
    void loadManifest();
    void processManifest(const QByteArray &data, const QString &dir);
};
