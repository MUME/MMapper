#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <functional>
#include <memory>
#include <vector>

#include <QByteArray>
#include <QString>

// Where WASM gets sideloaded assets from (HTTP, listed by the asset manifest). Installed by
// MainWindow once the MediaLibrary exists; absent on desktop, where assets are read from
// files. Paths are relative to the assets directory, e.g. "pixmaps/spring/terrain-forest.png".
struct NODISCARD AssetSource final
{
    // Does the manifest list anything whose path starts with the prefix?
    std::function<bool(const QString &prefix)> hasAnyUnder;
    std::function<bool(const QString &path)> isListed;
    // Fetches the asset asynchronously. Empty bytes mean failure.
    std::function<void(const QString &path, std::function<void(QByteArray)>)> fetch;
};
extern void setAssetSource(AssetSource source);
NODISCARD extern const AssetSource *getAssetSource();

// Streams an ordered list of assets without holding more than a few compressed ones in
// memory. No GL and no decoding: the consumer takes the bytes, decodes, uploads and drops them.
//
// A fetch slot is only released when its item is taken, so at most MAX_IN_FLIGHT compressed
// assets exist at any time (in flight or waiting to be taken).
class NODISCARD AssetStreamLoader final
{
public:
    static constexpr const int MAX_IN_FLIGHT = 6;

    struct NODISCARD Item final
    {
        int index = 0;
        // Empty means "not available": not listed, the fetch failed, or it was empty.
        QByteArray bytes;
    };

    using FetchFn = std::function<void(const QString &, std::function<void(QByteArray)>)>;
    using ListedFn = std::function<bool(const QString &)>;

private:
    struct State;
    std::shared_ptr<State> m_state;
    FetchFn m_fetch;
    ListedFn m_listed;
    std::function<void()> m_notify;

public:
    // notify() is called whenever new items may be ready (so the owner can repaint).
    AssetStreamLoader(FetchFn fetch, ListedFn listed, std::function<void()> notify);
    ~AssetStreamLoader();

    // Starts loading, superseding any load in progress. paths[i] is item i.
    void begin(const std::vector<QString> &paths);
    void cancel();

    NODISCARD bool isActive() const;
    // True once every item has been taken.
    NODISCARD bool isDone() const;
    NODISCARD int size() const;
    NODISCARD bool hasReady() const;
    // Up to max items that are ready, in index order. Releases their fetch slots.
    NODISCARD std::vector<Item> take(int max);

private:
    void pump();
};
