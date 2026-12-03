#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <functional>

#include <QFileSystemWatcher>
#include <QImage>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

class NODISCARD_QOBJECT MediaLibrary final : public QObject
{
    Q_OBJECT

private:
    QFileSystemWatcher m_watcher;
    QMap<QString, QString> m_audioFiles;
    QMap<QString, QString> m_imageFiles;

    QStringList m_audioExtensions;
    QStringList m_imageExtensions;

    QTimer m_rescanTimer;                   // coalesces bursts of watcher events
    bool m_changedOutsidePortraits = false; // what the pending watcher events touched
    QNetworkAccessManager *m_network = nullptr;
    QSet<QString> m_pendingFetches;

public:
    explicit MediaLibrary(QObject *parent = nullptr);

    NODISCARD QString findAudio(const QString &subDir, const QString &name) const;
    NODISCARD QString findImage(const QString &subDir, const QString &name) const;
    // Lets callers report "0 images found" hints without duplicating
    // scanDirectories()'s bookkeeping.
    NODISCARD int numImages() const { return static_cast<int>(m_imageFiles.size()); }
    // Every image found under `subDir` (key is "subDir/relative/name", value is the path).
    NODISCARD QMap<QString, QString> listImages(const QString &subDir) const;

    // Rescans everything and rewatches the directories, e.g. after a new subdirectory was
    // created or the resources directory changed. sig_mediaChanged is only emitted if audio
    // or non-portrait files changed, since it restarts the music.
    void rescan();

    void fetchAsync(const QString &path, std::function<void(const QByteArray &)> callback);

signals:
    void sig_mediaChanged();
    // some image was added, removed or moved (including portraits)
    void sig_imagesChanged();

private:
    void scanDirectories();
    void updateWatchedPaths();
    void rescanImpl(bool fromWatcher);
    void onWatcherEvent(const QString &path);
    void scanPath(const QString &path, const QString &rootPath);
    void loadManifest();
    void processManifest(const QByteArray &data, const QString &dir);
};
