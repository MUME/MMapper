// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "AssetStreamLoader.h"

#include <algorithm>
#include <map>
#include <utility>

namespace { // anonymous
AssetSource g_source;
bool g_hasSource = false;
} // namespace

void setAssetSource(AssetSource source)
{
    g_source = std::move(source);
    g_hasSource = true;
}

const AssetSource *getAssetSource()
{
    return g_hasSource ? &g_source : nullptr;
}

// Shared with in-flight callbacks, which only hold a weak reference, so a destroyed or
// superseded loader never receives late data.
struct AssetStreamLoader::State final
{
    bool active = false;
    std::vector<QString> paths;
    int nextToRequest = 0;
    int slotsUsed = 0; // requested (or unlisted) and not yet taken
    int numTaken = 0;
    std::map<int, QByteArray> ready; // index -> bytes, ordered
};

AssetStreamLoader::AssetStreamLoader(FetchFn fetch, ListedFn listed, std::function<void()> notify)
    : m_state{std::make_shared<State>()}
    , m_fetch{std::move(fetch)}
    , m_listed{std::move(listed)}
    , m_notify{std::move(notify)}
{}

AssetStreamLoader::~AssetStreamLoader()
{
    cancel();
}

void AssetStreamLoader::cancel()
{
    // Replacing the state orphans every pending callback.
    m_state = std::make_shared<State>();
}

void AssetStreamLoader::begin(const std::vector<QString> &paths)
{
    cancel();
    m_state->active = true;
    m_state->paths = paths;
    pump();
}

bool AssetStreamLoader::isActive() const
{
    return m_state->active;
}

int AssetStreamLoader::size() const
{
    return static_cast<int>(m_state->paths.size());
}

bool AssetStreamLoader::hasReady() const
{
    return !m_state->ready.empty();
}

bool AssetStreamLoader::isDone() const
{
    return m_state->active && m_state->numTaken == size();
}

void AssetStreamLoader::pump()
{
    State &s = *m_state;
    const int n = size();
    while (s.active && s.nextToRequest < n && s.slotsUsed < MAX_IN_FLIGHT) {
        const int index = s.nextToRequest++;
        ++s.slotsUsed;
        const QString &path = s.paths[static_cast<size_t>(index)];
        if (!m_listed || !m_fetch || !m_listed(path)) {
            s.ready.emplace(index, QByteArray{});
            continue;
        }
        const std::weak_ptr<State> weak = m_state;
        m_fetch(path, [weak, index, notify = m_notify](QByteArray bytes) {
            if (const auto st = weak.lock()) {
                st->ready.insert_or_assign(index, std::move(bytes));
                if (notify) {
                    notify();
                }
            }
        });
    }
}

std::vector<AssetStreamLoader::Item> AssetStreamLoader::take(const int max)
{
    std::vector<Item> result;
    State &s = *m_state;
    while (static_cast<int>(result.size()) < max && !s.ready.empty()) {
        auto it = s.ready.begin();
        result.push_back(Item{it->first, std::move(it->second)});
        s.ready.erase(it);
        --s.slotsUsed;
        ++s.numTaken;
    }
    pump();
    // Items that became ready synchronously (unlisted) need another repaint to be taken.
    if (!s.ready.empty() && m_notify) {
        m_notify();
    }
    return result;
}
