#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/ChangeMonitor.h"
#include "../opengl/OpenGLTypes.h" // MMTextureId forward-declared here
#include "PortraitKey.h"

#include <memory>

#ifndef Q_OS_WASM
#include <QFileSystemWatcher>
#endif
#include <QHash>
#include <QMap>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVector>

class MMTexture; // forward
class OpenGL;
using SharedMMTexture = std::shared_ptr<MMTexture>; // …

enum class NODISCARD PortraitImportResultEnum { IMPORTED, ALREADY_EXISTS, FAILED };

class NODISCARD_QOBJECT PortraitManager final : public QObject
{
    Q_OBJECT

public:
    explicit PortraitManager(QObject *parent = nullptr);
    ~PortraitManager() final;

    // full-size image (for the map's GL texture)
    QPixmap getPortrait(const QString &displayName, bool bearForm = false);
    // image scaled to fit a square of `size` logical pixels (for the group table); cached
    QPixmap getScaledPortrait(const QString &displayName,
                              bool bearForm,
                              int size,
                              qreal devicePixelRatio);
    const QMap<QString, QString> &availableFiles() const { return m_availableFiles; }
    PortraitImportResultEnum importPortraitImage(const QString &sourcePath,
                                                 bool replaceExisting,
                                                 QString &portraitName,
                                                 QString &errorMessage);
    void setDefaultBearPortrait(const QString &portraitName);
    static void setOverride(bool bearForm, const QString &displayName, const QString &portraitName);
    MMTextureId textureIdFor(const QString &key, bool bearForm = false); // ← per-portrait cache
    MMTextureId uploadNow(const QString &key, bool bearForm, const QPixmap &px);
    SharedMMTexture textureById(MMTextureId id) const;
    void invalidateTextures();
    void processPendingTextureChanges(OpenGL &gl);

    static void cleanupOpenGLTexturesIfCreated(OpenGL &gl);

public slots:
    void slot_resourcesDirectoryChanged();

signals:
    void sig_portraitsChanged();

private:
    void scanDirectories();
    void scheduleDirectoryScan();
    void clearOpenGLTextures(OpenGL &gl);
    void onChoicesChanged();
    QPixmap loadFile(const QString &path);

    QMap<QString, QString> m_availableFiles;
#ifndef Q_OS_WASM
    // not available on wasm; rescans there are explicit (after an import or a directory change)
    QFileSystemWatcher m_watcher;
#endif
    QTimer m_rescanTimer;
    QHash<QString, QPixmap> m_scaledCache;
    QSet<QString> m_warnedMissing;
    ChangeMonitor::Lifetime m_configLifetime;
    QPixmap m_fallbackPixmap;

    QHash<QString, MMTextureId> m_textureCache; // key → GL id
    QVector<SharedMMTexture> m_ownedTextures;   // keep textures alive
    bool m_pendingTextureChanges = false;
};

PortraitManager &portraitManager();
