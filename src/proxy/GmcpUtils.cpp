// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "GmcpUtils.h"

#include "../global/ConfigConsts.h"
#include "../global/Consts.h"
#include "../global/TextUtils.h"
#include "../global/tests.h"
#include "GmcpMessage.h"

#include <sstream>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QString>

using namespace char_consts;

namespace GmcpUtils {

QString escapeGmcpStringData(const QString &str)
{
    using namespace char_consts;
    QString result;
    for (const QChar c : str) {
        if (c == C_DQUOTE) {
            result.append(C_BACKSLASH);
            result.append(C_DQUOTE);
        } else if (c == C_BACKSLASH) {
            result.append(C_BACKSLASH);
            result.append(C_BACKSLASH);
        } else if (c == C_NEWLINE) {
            result.append(C_BACKSLASH);
            result.append('n');
        } else if (c == C_CARRIAGE_RETURN) {
            result.append(C_BACKSLASH);
            result.append('r');
        } else if (c == C_BACKSPACE) {
            // this should probably *NEVER* be sent
            result.append(C_BACKSLASH);
            result.append('b');
        } else if (c == C_FORM_FEED) {
            // this should probably *NEVER* be sent
            result.append(C_BACKSLASH);
            result.append('f');
        } else if (c == C_TAB) {
            result.append(C_BACKSLASH);
            result.append('t');
        } else {
            result.append(c);
        }
    }
    return result;
}

GmcpMessage makeCharLoginMessage(const QString &name, const QString &password)
{
    QJsonObject obj;
    obj["name"] = name;
    obj["password"] = password;
    const QString json = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    return GmcpMessage{GmcpMessageTypeEnum::CHAR_LOGIN, GmcpJson{json}};
}

std::vector<GmcpMessage> makeCommChannelEnableMessages(const GmcpMessage &list)
{
    std::vector<GmcpMessage> result;
    if (!list.isCommChannelList() || !list.getJsonDocument()) {
        return result;
    }
    const auto optArray = list.getJsonDocument()->getArray();
    if (!optArray) {
        return result;
    }
    QSet<QString> seen;
    for (const auto &entry : optArray.value()) {
        const auto optObj = entry.getObject();
        if (!optObj) {
            continue;
        }
        const auto optName = optObj->getString("name");
        if (!optName || optName->isEmpty() || seen.contains(*optName)) {
            continue;
        }
        seen.insert(*optName);
        const QString json = QString(C_DQUOTE) + escapeGmcpStringData(*optName) + C_DQUOTE;
        result.emplace_back(GmcpMessageTypeEnum::COMM_CHANNEL_ENABLE, GmcpJson{json});
    }
    return result;
}

std::optional<QString> getCommChannelName(const GmcpMessage &msg)
{
    if (msg.isCommChannelText()) {
        if (const auto &optDoc = msg.getJsonDocument()) {
            if (const auto optObj = optDoc->getObject()) {
                return optObj->getString("channel");
            }
        }
        return std::nullopt;
    }

    if (msg.isCommChannelEnable() && msg.getJson()) {
        // The body is a bare JSON string, which QJsonDocument can't parse on its own.
        const QString wrapped = QString(C_OPEN_BRACKET) + msg.getJson()->toQString()
                                + C_CLOSE_BRACKET;
        const QJsonDocument doc = QJsonDocument::fromJson(wrapped.toUtf8());
        if (doc.isArray() && doc.array().size() == 1 && doc.array().first().isString()) {
            return doc.array().first().toString();
        }
    }
    return std::nullopt;
}
} // namespace GmcpUtils

namespace test {
void testGmcpUtils()
{
    using namespace char_consts;
    QString s;
    s.append(C_DQUOTE);
    s.append(C_BACKSLASH);
    s.append(C_BACKSPACE);
    s.append(C_FORM_FEED);
    s.append(QChar(char16_t(0xFF)));
    s.append(QChar(char16_t(0x100)));
    s.append(C_CARRIAGE_RETURN);
    s.append(C_NEWLINE);
    TEST_ASSERT(s.size() == 8);

    const auto result = GmcpUtils::escapeGmcpStringData(s);
    TEST_ASSERT(result.size() == 14);

    const auto str = mmqt::toStdStringUtf8(result);
    const auto expected = "\\\""
                          "\\\\"
                          "\\b"
                          "\\f"
                          "\xC3\xBF"
                          "\xC4\x80"
                          "\\r"
                          "\\n";
    TEST_ASSERT(str == expected);
}
} // namespace test
