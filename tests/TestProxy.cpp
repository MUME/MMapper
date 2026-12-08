// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "TestProxy.h"

#include "../src/global/TextUtils.h"
#include "../src/proxy/GmcpMessage.h"
#include "../src/proxy/GmcpModule.h"
#include "../src/proxy/GmcpUtils.h"
#include "../src/proxy/NewEnviron.h"
#include "../src/proxy/telnetfilter.h"

#include <QDebug>
#include <QtTest/QtTest>

void TestProxy::escapeTest()
{
    QCOMPARE(GmcpUtils::escapeGmcpStringData(R"(12345)"), QString(R"(12345)"));
    QCOMPARE(GmcpUtils::escapeGmcpStringData(R"(1.0)"), QString(R"(1.0)"));
    QCOMPARE(GmcpUtils::escapeGmcpStringData(R"(true)"), QString(R"(true)"));
    QCOMPARE(GmcpUtils::escapeGmcpStringData(R"("Hello")"), QString(R"(\"Hello\")"));
    QCOMPARE(GmcpUtils::escapeGmcpStringData("\\\n\r\b\f\t"), QString(R"(\\\n\r\b\f\t)"));
}

void TestProxy::gmcpMessageDeserializeTest()
{
    GmcpMessage gmcp1 = GmcpMessage::fromRawBytes(R"(Core.Hello { "Hello": "world" })");
    QCOMPARE(gmcp1.getName().toQByteArray(), QByteArray("Core.Hello"));
    QCOMPARE(gmcp1.getJson()->toQString(), mmqt::toQStringUtf8(R"({ "Hello": "world" })"));

    GmcpMessage gmcp2 = GmcpMessage::fromRawBytes(R"(Core.Goodbye)");
    QCOMPARE(gmcp2.getName().toQByteArray(), QByteArray("Core.Goodbye"));
    QVERIFY(!gmcp2.getJson());

    GmcpMessage gmcp3 = GmcpMessage::fromRawBytes(R"(External.Discord.Hello)");
    QCOMPARE(gmcp3.getName().toQByteArray(), QByteArray("External.Discord.Hello"));
    QVERIFY(!gmcp3.getJson());
}

void TestProxy::gmcpMessageSerializeTest()
{
    GmcpMessage gmcp1(GmcpMessageTypeEnum::CORE_HELLO);
    QCOMPARE(gmcp1.toRawBytes(), QByteArray("Core.Hello"));

    GmcpMessage gmcp2(GmcpMessageTypeEnum::CORE_HELLO, GmcpJson{"{}"});
    QCOMPARE(gmcp2.toRawBytes(), QByteArray("Core.Hello {}"));
}

void TestProxy::gmcpModuleTest()
{
    GmcpModule module1("Char 1");
    QCOMPARE(mmqt::toQByteArrayUtf8(module1.getNormalizedName()), QByteArray("char"));
    QCOMPARE(module1.getVersion().asUint32(), 1u);
    QVERIFY(module1.isSupported());

    GmcpModule module2("Char.Skills 1");
    QCOMPARE(mmqt::toQByteArrayUtf8(module2.getNormalizedName()), QByteArray("char.skills"));
    QCOMPARE(module2.getVersion().asUint32(), 1u);
    QVERIFY(!module2.isSupported());

    GmcpModule module3("Room");
    QCOMPARE(mmqt::toQByteArrayUtf8(module3.getNormalizedName()), QByteArray("room"));
    QCOMPARE(module3.getVersion().asUint32(), 0u);
    QVERIFY(module3.isSupported());
}

void TestProxy::gmcpNumberBodyTest()
{
    const auto number = [](const char *const raw) {
        return GmcpMessage::fromRawBytes(QByteArray{raw}).getJsonDocument()->getInt();
    };

    QCOMPARE(number("Room.Chars.Remove 1 "), std::optional<int32_t>{1});
    QCOMPARE(number("Room.Chars.Remove -5"), std::optional<int32_t>{-5});
    QCOMPARE(number("Room.Chars.Remove +7"), std::optional<int32_t>{7});

    // a bare JSON string is not a number, and is no reason to warn
    QTest::failOnWarning(QRegularExpression{"Exception in number parsing"});
    QCOMPARE(number(R"(Comm.Channel.Enable "tales")"), std::optional<int32_t>{});
    QCOMPARE(number("Comm.Channel.Enable -"), std::optional<int32_t>{});
}

void TestProxy::gmcpCommChannelTest()
{
    GmcpModule module("Comm.Channel 1");
    QCOMPARE(mmqt::toQByteArrayUtf8(module.getNormalizedName()), QByteArray("comm.channel"));
    QCOMPARE(module.getVersion().asUint32(), 1u);
    QVERIFY(module.isSupported());
    QVERIFY(module.getType() == GmcpModuleTypeEnum::COMM_CHANNEL);

    // captured from MUME
    const GmcpMessage list = GmcpMessage::fromRawBytes(
        R"(Comm.Channel.List [{"caption":"Tales","command":"narrate","name":"tales"},)"
        R"({"caption":"Whispers","command":"whisper","name":"whispers"},)"
        R"({"caption":"Tells","command":"tell","name":"tells"},)"
        R"({"caption":"Prayers","command":"pray","name":"prayers"},)"
        R"({"caption":"Songs","command":"sing","name":"songs"},)"
        R"({"caption":"Questions","command":"ask","name":"questions"},)"
        R"({"caption":"Says","command":"say","name":"says"},)"
        R"({"caption":"Socials","command":"smile","name":"socials"},)"
        R"({"caption":"Emotes","command":"emote","name":"emotes"},)"
        R"({"caption":"Yells","command":"yell","name":"yells"}])");
    QVERIFY(list.isCommChannelList());

    const auto enables = GmcpUtils::makeCommChannelEnableMessages(list);
    QCOMPARE(enables.size(), size_t{10});
    QVERIFY(enables.front().isCommChannelEnable());
    QCOMPARE(enables.front().toRawBytes(), QByteArray(R"(Comm.Channel.Enable "tales")"));
    QCOMPARE(enables.back().toRawBytes(), QByteArray(R"(Comm.Channel.Enable "yells")"));

    // entries without a usable name are skipped; other messages give nothing
    const GmcpMessage odd = GmcpMessage::fromRawBytes(
        R"(Comm.Channel.List [{"caption":"No name"},{"name":""},"tells",{"name":"a\"b"}])");
    const auto oddEnables = GmcpUtils::makeCommChannelEnableMessages(odd);
    QCOMPARE(oddEnables.size(), size_t{1});
    QCOMPARE(oddEnables.front().toRawBytes(), QByteArray(R"(Comm.Channel.Enable "a\"b")"));
    QVERIFY(GmcpUtils::makeCommChannelEnableMessages(GmcpMessage::fromRawBytes("Comm.Channel.List"))
                .empty());
    QVERIFY(GmcpUtils::makeCommChannelEnableMessages(
                GmcpMessage::fromRawBytes(R"(Char.Name {"name":"tales"})"))
                .empty());

    // captured from MUME (talker renamed)
    const GmcpMessage text = GmcpMessage::fromRawBytes(
        R"(Comm.Channel.Text {"channel":"tells","talker":"Bilbo","talker-type":"player",)"
        R"("text":"\u001b[3mBilbo\u001b[0m tells you 'no'"})");
    QVERIFY(text.isCommChannelText());
    QVERIFY(GmcpMessage::fromRawBytes(R"(Comm.Channel.Enable "tales")").isCommChannelEnable());

    // a name listed twice is enabled once
    const GmcpMessage twice = GmcpMessage::fromRawBytes(
        R"(Comm.Channel.List [{"name":"tales"},{"name":"tells"},{"name":"tales"}])");
    QCOMPARE(GmcpUtils::makeCommChannelEnableMessages(twice).size(), size_t{2});

    // the channel of a message, used to forward only what the client enabled
    using OptName = std::optional<QString>;
    const auto channelOf = [](const char *const raw) {
        return GmcpUtils::getCommChannelName(GmcpMessage::fromRawBytes(QByteArray{raw}));
    };
    QCOMPARE(GmcpUtils::getCommChannelName(text), OptName{"tells"});
    QCOMPARE(channelOf(R"(Comm.Channel.Enable "tales")"), OptName{"tales"});
    QCOMPARE(channelOf(R"(Comm.Channel.Enable "a\"b")"), OptName{"a\"b"});
    QCOMPARE(channelOf(R"(Comm.Channel.Enable ["tales"])"), OptName{});
    QCOMPARE(channelOf(R"(Comm.Channel.Enable)"), OptName{});
    QCOMPARE(channelOf(R"(Comm.Channel.Text {"text":"no channel"})"), OptName{});
    QCOMPARE(channelOf(R"(Comm.Channel.List [{"name":"tales"}])"), OptName{});
}

void TestProxy::telnetFilterTest()
{
    test::test_telnetfilter();
}

void TestProxy::newEnvironTest()
{
    using namespace new_environ;
    const auto bytes = [](std::initializer_list<char> list) {
        return QByteArray(list.begin(), static_cast<qsizetype>(list.size()));
    };

    const std::vector<Variable> known{{false, "CLIENT_NAME", QByteArray{"MMapper"}},
                                      {false, "MTTS", QByteArray{"781"}}};

    // "SEND" and "SEND VAR" both ask for everything
    const QByteArray all = bytes({IS, VAR}) + "CLIENT_NAME" + bytes({VAL}) + "MMapper"
                           + bytes({VAR}) + "MTTS" + bytes({VAL}) + "781";
    QCOMPARE(makeReply(bytes({SEND}), known), all);
    QCOMPARE(makeReply(bytes({SEND, VAR}), known), all);

    // MUME's request: all VARs plus OSC_HYPERLINKS, a USERVAR that it asks for as a VAR
    const std::vector<Variable> withLinks{{false, "MTTS", QByteArray{"781"}},
                                          {true, "OSC_HYPERLINKS", QByteArray{"1"}}};
    QCOMPARE(makeReply(bytes({SEND, VAR, VAR}) + "OSC_HYPERLINKS", withLinks),
             bytes({IS, VAR}) + "MTTS" + bytes({VAL}) + "781" + bytes({VAR}) + "OSC_HYPERLINKS"
                 + bytes({VAL}) + "1");
    // all VARs leaves the USERVAR out
    QCOMPARE(makeReply(bytes({SEND, VAR}), withLinks),
             bytes({IS, VAR}) + "MTTS" + bytes({VAL}) + "781");

    // names match regardless of type; the reply uses the requested type
    QCOMPARE(makeReply(bytes({SEND, USERVAR}) + "MTTS", known),
             bytes({IS, USERVAR}) + "MTTS" + bytes({VAL}) + "781");

    // "SEND VAR USERVAR" asks for all of both types
    QCOMPARE(makeReply(bytes({SEND, VAR, USERVAR}), known), all);

    // specific variables, in the requested order; unknown ones are undefined
    QCOMPARE(makeReply(bytes({SEND, VAR}) + "MTTS" + bytes({VAR}) + "IPADDRESS" + bytes({USERVAR})
                           + "FOO",
                       known),
             bytes({IS, VAR}) + "MTTS" + bytes({VAL}) + "781" + bytes({VAR}) + "IPADDRESS"
                 + bytes({USERVAR}) + "FOO");

    // control bytes in names and values are escaped, and round-trip
    const std::vector<Variable> odd{{false, bytes({'A', ESC, 'B'}), bytes({VAR, 'x', USERVAR})}};
    const QByteArray encoded = encode(INFO, odd);
    QCOMPARE(encoded, bytes({INFO, VAR, 'A', ESC, ESC, 'B', VAL, ESC, VAR, 'x', ESC, USERVAR}));
    const auto parsed = parseVariables(encoded.mid(1));
    QCOMPARE(parsed.size(), size_t{1});
    QCOMPARE(parsed[0].name, odd[0].name);
    QCOMPARE(parsed[0].value, odd[0].value);

    // merge replaces variables of the same name and type, and appends new ones
    std::vector<Variable> merged{{false, "MTTS", QByteArray{"13"}}};
    merge(merged, {{false, "MTTS", QByteArray{"781"}}, {true, "MTTS", QByteArray{"1"}}});
    QCOMPARE(merged.size(), size_t{2});
    QCOMPARE(merged[0].value, std::optional<QByteArray>{QByteArray{"781"}});
    QVERIFY(merged[1].isUserVar);

    // a defined-but-empty value is distinct from an undefined one
    const auto empty = parseVariables(bytes({VAR}) + "X" + bytes({VAL, VAR}) + "Y");
    QCOMPARE(empty.size(), size_t{2});
    QCOMPARE(empty[0].value, std::optional<QByteArray>{QByteArray{}});
    QVERIFY(!empty[1].value.has_value());
}

QTEST_MAIN(TestProxy)
