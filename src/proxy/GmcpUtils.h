#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "../global/macros.h"

#include <optional>
#include <vector>

class GmcpMessage;
class QString;

namespace GmcpUtils {
NODISCARD QString escapeGmcpStringData(const QString &);
// One Comm.Channel.Enable per channel named in a Comm.Channel.List message.
NODISCARD std::vector<GmcpMessage> makeCommChannelEnableMessages(const GmcpMessage &list);
// Char.Login with the given credentials.
NODISCARD GmcpMessage makeCharLoginMessage(const QString &name, const QString &password);
// The channel name of a Comm.Channel.Enable or Comm.Channel.Text message.
NODISCARD std::optional<QString> getCommChannelName(const GmcpMessage &msg);
} // namespace GmcpUtils

namespace test {
extern void testGmcpUtils();
} // namespace test
