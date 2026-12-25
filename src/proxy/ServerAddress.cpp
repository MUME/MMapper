// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "ServerAddress.h"

#include "../global/Consts.h"

bool isLiveMume(const QString &host, const uint16_t port)
{
    static constexpr const uint16_t LIVE_PORT = 4242;
    QString name = host.trimmed().toLower();
    if (name.endsWith(char_consts::C_PERIOD)) {
        name.chop(1);
    }
    return port == LIVE_PORT && (name == "mume.org" || name == "www.mume.org");
}

QString getDefaultWebSocketUrl(const QString &host, const uint16_t port)
{
    return isLiveMume(host, port) ? makeWebSocketUrl("mume.org").toString() : QString{};
}

QUrl makeWebSocketUrl(const QString &host)
{
    QUrl url;
    url.setScheme("wss");
    url.setHost(host); // adds the brackets that an IPv6 address needs
    url.setPath("/ws-play/");
    return url;
}

QUrl parseWebSocketUrl(const QString &s)
{
    QUrl url{s.trimmed(), QUrl::StrictMode};
    if (!url.isValid() || url.scheme() != "wss" || url.host().isEmpty()
        || !url.userInfo().isEmpty()) {
        return QUrl{};
    }
    return url;
}
