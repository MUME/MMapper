// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestAssetStreamLoader.h"

#include "../src/display/AssetStreamLoader.h"

#include <functional>
#include <memory>
#include <vector>

#include <QtTest/QtTest>

namespace { // anonymous

struct Pending final
{
    QString path;
    std::function<void(QByteArray)> cb;
};

struct Harness final
{
    std::vector<Pending> pending;
    int fetches = 0;
    int notifies = 0;
    bool listAll = true;
    std::unique_ptr<AssetStreamLoader> loader;

    Harness()
        : loader{std::make_unique<AssetStreamLoader>(
              [this](const QString &p, std::function<void(QByteArray)> cb) {
                  ++fetches;
                  pending.push_back(Pending{p, std::move(cb)});
              },
              [this](const QString &) { return listAll; },
              [this]() { ++notifies; })}
    {}
};

std::vector<QString> paths(const int n)
{
    std::vector<QString> result;
    for (int i = 0; i < n; ++i) {
        result.push_back(QString("tile-%1.png").arg(i));
    }
    return result;
}

} // namespace

void TestAssetStreamLoader::unlistedTilesUseOriginalWithoutFetching()
{
    Harness h;
    h.listAll = false;
    h.loader->begin(paths(3));
    QCOMPARE(h.fetches, 0);
    const auto items = h.loader->take(10);
    QCOMPARE(items.size(), size_t{3});
    for (const auto &item : items) {
        QVERIFY(item.bytes.isEmpty());
    }
    QVERIFY(h.loader->isDone());
}

void TestAssetStreamLoader::limitsTilesInFlightUntilTaken()
{
    Harness h;
    h.loader->begin(paths(20));
    QCOMPARE(h.fetches, AssetStreamLoader::MAX_IN_FLIGHT);

    // Completing a fetch does not free its slot: the compressed tile is still held.
    h.pending[0].cb("a");
    h.pending[1].cb("b");
    QCOMPARE(h.fetches, AssetStreamLoader::MAX_IN_FLIGHT);
    QVERIFY(h.notifies > 0);

    // Taking tiles releases slots and starts the next downloads.
    const auto items = h.loader->take(1);
    QCOMPARE(items.size(), size_t{1});
    QCOMPARE(items[0].index, 0);
    QCOMPARE(items[0].bytes, QByteArray("a"));
    QCOMPARE(h.fetches, AssetStreamLoader::MAX_IN_FLIGHT + 1);
}

void TestAssetStreamLoader::failedFetchYieldsEmptyBytes()
{
    Harness h;
    h.loader->begin(paths(1));
    h.pending[0].cb(QByteArray{});
    const auto items = h.loader->take(1);
    QCOMPARE(items.size(), size_t{1});
    QVERIFY(items[0].bytes.isEmpty());
    QVERIFY(h.loader->isDone());
}

void TestAssetStreamLoader::supersededLoadIgnoresStaleCallbacks()
{
    Harness h;
    h.loader->begin(paths(2));
    auto stale = h.pending[0].cb;
    h.loader->begin(paths(2));

    stale("old");
    QVERIFY(h.loader->take(10).empty());

    h.pending[2].cb("new0");
    h.pending[3].cb("new1");
    const auto items = h.loader->take(10);
    QCOMPARE(items.size(), size_t{2});
    QCOMPARE(items[0].bytes, QByteArray("new0"));
}

void TestAssetStreamLoader::destroyedLoaderIgnoresLateCallbacks()
{
    Harness h;
    h.loader->begin(paths(1));
    auto cb = h.pending[0].cb;
    h.loader.reset();
    cb("late"); // must not crash or notify
    QCOMPARE(h.notifies, 0);
}

void TestAssetStreamLoader::doneOnlyAfterEveryLayerTaken()
{
    Harness h;
    h.loader->begin(paths(2));
    QVERIFY(!h.loader->isDone());
    h.pending[0].cb("a");
    std::ignore = h.loader->take(10);
    QVERIFY(!h.loader->isDone());
    h.pending[1].cb("b");
    std::ignore = h.loader->take(10);
    QVERIFY(h.loader->isDone());
}

QTEST_MAIN(TestAssetStreamLoader)
