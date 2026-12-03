#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/ChangeMonitor.h"
#include "PortraitAtlas.h"
#include "PortraitKey.h"

#include <cstdint>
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

enum class NODISCARD PortraitImportResultEnum { IMPORTED, ALREADY_EXISTS, FAILED };

class NODISCARD_QOBJECT PortraitManager final : public QObject
{
    Q_OBJECT

public:
    explicit PortraitManager(QObject *parent = nullptr);
    ~PortraitManager() final;

    // full-size image
    QPixmap getPortrait(const QString &displayName, bool bearForm = false);
    // image scaled to fit a square of `size` logical pixels (for the group table); cached
    QPixmap getScaledPortrait(const QString &displayName,
                              bool bearForm,
                              int size,
                              qreal devicePixelRatio);
    // the layer of the map's portrait texture to draw this character with
    NODISCARD uint32_t getSlot(const QString &displayName, bool bearForm);
    NODISCARD PortraitAtlas &getAtlas() { return m_atlas; }
    const QMap<QString, QString> &availableFiles() const { return m_availableFiles; }
    PortraitImportResultEnum importPortraitImage(const QString &sourcePath,
                                                 bool replaceExisting,
                                                 QString &portraitName,
                                                 QString &errorMessage);
    void setDefaultBearPortrait(const QString &portraitName);
    static void setOverride(bool bearForm, const QString &displayName, const QString &portraitName);

public slots:
    void slot_resourcesDirectoryChanged();

signals:
    void sig_portraitsChanged();

private:
    void scanDirectories();
    void scheduleDirectoryScan();
    void onChoicesChanged();
    QPixmap loadFile(const QString &path);
    NODISCARD PortraitChoice resolve(const QString &displayName, bool bearForm);

    QMap<QString, QString> m_availableFiles;
#ifndef Q_OS_WASM
    // not available on wasm; rescans there are explicit (after an import or a directory change)
    QFileSystemWatcher m_watcher;
#endif
    QTimer m_rescanTimer;
    QHash<QString, QPixmap> m_scaledCache;
    QHash<QString, uint32_t> m_slotCache; // (name, form) -> atlas layer
    PortraitAtlas m_atlas;
    QSet<QString> m_warnedMissing;
    ChangeMonitor::Lifetime m_configLifetime;
    QPixmap m_fallbackPixmap;
};
