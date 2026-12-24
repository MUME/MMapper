// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "TestProxy.h"

#include "../src/configuration/configuration.h"
#include "../src/global/TextUtils.h"
#include "../src/global/io.h"
#include "../src/proxy/GmcpMessage.h"
#include "../src/proxy/GmcpModule.h"
#include "../src/proxy/GmcpUtils.h"
#include "../src/proxy/NewEnviron.h"
#include "../src/proxy/ServerAddress.h"
#include "../src/proxy/mumesocket.h"
#include "../src/proxy/telnetfilter.h"

#include <tuple>
#include <utility>

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslSocket>
#include <QTcpServer>
#include <QTcpSocket>
#ifndef MMAPPER_NO_WEBSOCKET
#include <QWebSocketServer>
#endif
#include <QtTest/QtTest>

namespace {

// Self-signed certificates for "localhost", which are only used by the tests below.
//
// Each was created with this command, which requires OpenSSL 3.4 or later:
//
//   openssl req -x509 -newkey rsa:2048 -noenc -sha256 -keyout key.pem -out cert.pem
//     -subj /CN=localhost -addext subjectAltName=DNS:localhost
//     -not_before 20200101000000Z -not_after 21200101000000Z
//
// They are valid from a date in the past, so that the tests also pass if the clock is slow.
struct NODISCARD TestIdentity final
{
    QByteArray cert;
    QByteArray key;
};

const TestIdentity identityA{R"(-----BEGIN CERTIFICATE-----
MIIDITCCAgmgAwIBAgIUZCmp78KQ2/uESdz/AEQoUrToYAAwDQYJKoZIhvcNAQEL
BQAwFDESMBAGA1UEAwwJbG9jYWxob3N0MCAXDTIwMDEwMTAwMDAwMFoYDzIxMjAw
MTAxMDAwMDAwWjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwggEiMA0GCSqGSIb3DQEB
AQUAA4IBDwAwggEKAoIBAQCmGiDM5yN281mkoOjXFt2CqkaSDxVO7GNZVrVP5iYp
PoYmFSvuI7BWbs+hdKIsAAg6wJTcR/Aog1xa4e2zk5sDdBFdSwdBIRF/GsYtSi/P
nYeqhuJIDz0t/OL9+fTANl17OAQDAGY/54zjPbeDSIeQF3PSGhdBg2fVWOAyNvmu
C4U4JfcnC68YeyGm7xRC3s5KLpLSeqHJYmo5Ax02PiB/5VzDQ4Ws7eT/TTuEy1fY
EHH0EPZT7kw/FdVoWXsBfMRvj2xFOdLbBMcs3hCXbyg9dz9al8VSAZeDVFkDTXpM
1C+DVNZeITY5KRV+O6TpyZRNOEQFaej8j9OIZFaYl0GfAgMBAAGjaTBnMB0GA1Ud
DgQWBBQgzXpn+dJB6YuGV7YvrooJ4z0l7DAfBgNVHSMEGDAWgBQgzXpn+dJB6YuG
V7YvrooJ4z0l7DAPBgNVHRMBAf8EBTADAQH/MBQGA1UdEQQNMAuCCWxvY2FsaG9z
dDANBgkqhkiG9w0BAQsFAAOCAQEAg+5yz0UGUHdJfPf12bbAgeNuMSxUaSFqnSUa
eihauB6MzrjysIcBHkpVYdpjIhukvRbJ8I2qA6rpdpg+SD7u4SGg68KnMx62lzCg
KbzHeiZjpZUWAzI96+EsrErfrvi/zOSyV2FsIvbkMVwdl5h6t5eFj42jyb9N0E53
aFLg0mWp5hOF2vH7sAneVuTa2wKytX5PYnhfs/RrfMjKGJ4aV4UI3LgZmi+BPmGY
C+FyQqUsgKfPRR07wz9TRFLWibY/u36XqoIKBabUzylJkU3Rv6qWWCodOXvBakgQ
tKj5L7jU+GkhZODB34chnW8BKqgihYphGmSZtjlsKj/uSTBSNQ==
-----END CERTIFICATE-----)",
                             R"(-----BEGIN PRIVATE KEY-----
MIIEvQIBADANBgkqhkiG9w0BAQEFAASCBKcwggSjAgEAAoIBAQCmGiDM5yN281mk
oOjXFt2CqkaSDxVO7GNZVrVP5iYpPoYmFSvuI7BWbs+hdKIsAAg6wJTcR/Aog1xa
4e2zk5sDdBFdSwdBIRF/GsYtSi/PnYeqhuJIDz0t/OL9+fTANl17OAQDAGY/54zj
PbeDSIeQF3PSGhdBg2fVWOAyNvmuC4U4JfcnC68YeyGm7xRC3s5KLpLSeqHJYmo5
Ax02PiB/5VzDQ4Ws7eT/TTuEy1fYEHH0EPZT7kw/FdVoWXsBfMRvj2xFOdLbBMcs
3hCXbyg9dz9al8VSAZeDVFkDTXpM1C+DVNZeITY5KRV+O6TpyZRNOEQFaej8j9OI
ZFaYl0GfAgMBAAECggEADKkagu5t8kJ452bUbetHlblriPUusfCsCe06rg0O2j9H
yQioFo4QgiYOxscLGBYl38SPaX2aPUb199TCDNldYWqsFX5YiTWqDb7OsuO1Yo/R
UsWBOJjgwuvu/rOEsk9H2ifaNm2wsteavN9sE3eoeD/cC3xYSsgSAV21iQj5CF5S
UEnM5pMajZseODpUBpXTlGfwfJTii5lAGiCJh/UknZ2Eo131gSr83E/0uzgZuOA6
W8IonsUs7dXVGUrnpeyQ9aiBKBPAl19qbKD+DvxKR4iw15RU3+2fxW4OFUekhw72
rZYxKqn0QHXbatFuMMr4/WF4pthic07mkTgTIDm0kQKBgQDURn+uJZxHLmfV087Y
KmHnuIIM0/V4kEKgaCbtJZHEviS6nuqPN6A5WlH37zZgSdBQE2aiqprP4yn49erq
ogY1BKNaazLI5K0Tn7WnbNKi+YL/DiFcdRb1iUbkcMECaNkuyEh71XdfQMD0avVW
yb7z3SxxXBcJ4w5xDU9VjqC8ewKBgQDIUNy3wAIws38HL6bDr0z+GNJvayEixnnl
ugFGSAVC2H/pVMNge8UCFYxYKO2T2H59KvK817ujBDbfzk1OoXWXrJS8X+iY/RKh
M8/AQTX+ht5DfxHFD8NS7sl1FbkZFI4qfIy1O5j7x3oA/mPxbGjU1DqpaGQO+xjy
r6Eh0nhgLQKBgQCq62zpKs1vnxTqXhZhhZa5fp3weEZhYj7Ta6lUL3j0omlufoC8
+nwfUfNIICt3UlfR8h0lAxuOIgnstQ4HCJjY3bguGLyWd1JIx8L7YSslIKRye80u
5fSrlXIohAVUzFl7SrbaRuJMJxZ2dxy+WclQEBk12YGPa2x4aNAlQqd3uwKBgHMV
ofkfoyJ/vXdPdSvvxvglIqFIlxz3kojdOGY8cmlZIQPY4vbHpQPxhVQRD41lUCZx
SkwcVXzuqugiCmAmevzM9hbTszpSCyX6Ml1uGatFqOR2WKsyxzEaZzuRY2p5WMQo
El79AoOEsx9nB9xoQEImPB2gD/xbXpXvOU/JL8dxAoGAHovs7HuYNWW6VEb5SVW2
lyb/Pz40tMC4yErlOqPmf5zWzJsu/YfZvFHpaFutIWUHGjX05SwG2hBqVKc0a9zW
trU6KLB4VnruUl6seLV+w48LceZFuEXSFu4+EeXtYKdzKCxwZVFWIzlFLLqRnx4v
QyJll6yKMMwTxQ2RUtsxtHs=
-----END PRIVATE KEY-----)"};

const TestIdentity identityB{R"(-----BEGIN CERTIFICATE-----
MIIDITCCAgmgAwIBAgIUKJFSWp+LWRpobUwlDrc6mZXohMswDQYJKoZIhvcNAQEL
BQAwFDESMBAGA1UEAwwJbG9jYWxob3N0MCAXDTIwMDEwMTAwMDAwMFoYDzIxMjAw
MTAxMDAwMDAwWjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwggEiMA0GCSqGSIb3DQEB
AQUAA4IBDwAwggEKAoIBAQC501PF7Pvkj+EZElI3MQJq3VPfbZmjM4cU0+rL2V3x
sFqYiky8GJM7ckklMdmabsjbZAgg7ez73n1/C++s2Cqdyz29z3gijn11wI/n7WDj
5N7PkLhlk8LOHWO4gsk+JWJw0WgHZexhzBejxMMv81v2XIR8g58Q57V+mVDHNUQg
QBkRPA9mw2v5LViWMqUnRK3nG81zJ9Qm0fGoCsZF4dboxVgHgHTOcGRFraNFWltF
uc5LbAkkg6aug4Wne3OKW+A/oumPxibeJ00KQsUD0QL5gzk6TmuBxsj/YMtf59aF
L/lkxXNPJrpR1TWgr2gmOHwLUDSem97LQYg01HlIa9/FAgMBAAGjaTBnMB0GA1Ud
DgQWBBRHfGumzED1HWGRvOnmz1//qzp53TAfBgNVHSMEGDAWgBRHfGumzED1HWGR
vOnmz1//qzp53TAPBgNVHRMBAf8EBTADAQH/MBQGA1UdEQQNMAuCCWxvY2FsaG9z
dDANBgkqhkiG9w0BAQsFAAOCAQEACQY7AI7WuqjXn4cQz2feQXvKydglNr3ze4V4
XWRQ30WOTserlZkm5A5WOtHPGEwEXoLB9rP3GxJwqHSw9eA066hXuKc27BPnPXfo
2zFgnmgSOUxl8uQJE3OBvjM3Ecr1JypfyhqPGUPAk6Vry+7cVZGo+cB5c/5S8FLU
6ANCwCXSMSIRF3gnp3UkUwXZS5Cxmf/3Cg2pAQ2sAp+cqOtxEHpu5XupD///J+P0
VebTYo+oC98WH2Bb1TGHGrUQVEzSyM3iAGwjk8lZSXnq9qWUk0/LNfgGFd2Z+IJG
zt+nA8SNW80C4RHZIkP7r/Wwzpin59Qc19tcLsbKo+5A3CGnDg==
-----END CERTIFICATE-----)",
                             R"(-----BEGIN PRIVATE KEY-----
MIIEvQIBADANBgkqhkiG9w0BAQEFAASCBKcwggSjAgEAAoIBAQC501PF7Pvkj+EZ
ElI3MQJq3VPfbZmjM4cU0+rL2V3xsFqYiky8GJM7ckklMdmabsjbZAgg7ez73n1/
C++s2Cqdyz29z3gijn11wI/n7WDj5N7PkLhlk8LOHWO4gsk+JWJw0WgHZexhzBej
xMMv81v2XIR8g58Q57V+mVDHNUQgQBkRPA9mw2v5LViWMqUnRK3nG81zJ9Qm0fGo
CsZF4dboxVgHgHTOcGRFraNFWltFuc5LbAkkg6aug4Wne3OKW+A/oumPxibeJ00K
QsUD0QL5gzk6TmuBxsj/YMtf59aFL/lkxXNPJrpR1TWgr2gmOHwLUDSem97LQYg0
1HlIa9/FAgMBAAECggEADIoouI4F74YQDBeS6buKbLizzLuCJyO2hV7JlOj9sG4U
pv+KLxU/dj7/lZ14EDZSoo9tBv/XQqXgdR7SlSjfM1fAOltSQY65A6WzcFSx+Z77
tCkRcHVYq30LOivFNcbjDjbrXLhxi6XwoHIKM+WpuoXCwP5G0Sa5tinVbCP5jW14
NVVyIdA8cv533WPJ6gM+qNVFCL3sEwXD48pqp61+kQRsG6zJIGjCOAZJl8+3dt+m
BAyvzHP7mCXZCt7GFAb23ywYZzmmtY+jaM1CKmQlqxN5/PxS/q9Kx7TpwwtpUsne
ErS6EgrZlOEm2edn8kiCVB3ec3O7ppl2MOpuI65EMQKBgQD4DA6SsrCT9cyp540p
in5Q9QFWhqtpBEzSwyUY5NBzsW1XQaRtqa84ELaHpSSTLNQG8qCu9fk2Oa0fLGV6
58UyPELG2sVzFEcWZfoLOtCYj194HU96BHFS/fCj0oznlQbje7zMPNvkDxOr6/g5
luW3NI4Bm70YEeZgKJOrx04gHQKBgQC/yI/z7uSqJ4DRMLxjVz6rM+xz+I7HaHSS
BpkRi4wmNDCL7LxnoMCsWYUQ6UXjCbIuDcM6ZPdR2y7WvNrQnlxHX60l9YNpiakM
yzPcGlAmYsegF3MfC5JUdfrhMcUTGu1TlVeuAI4QbDe6NgR/PeFsCOe7+roDSEUG
+STP0Dj9yQKBgAi9PAI1I32DCnvt+Y4+H+cwSqTGx+FCUoaWc4cmAKYi2Sxa1rU6
Zj7+b7/ltJ0u1iWMhNbFOcuMSqovgT/MTKlRcDTbXluImlySqTWeE91cJ8vulG9D
Gs8GvWS4NVivane3U1aKymCFm3bSMIOu6lcDFgG+f/IKJ2i55UIHGpyNAoGBALRG
Lyq5ELDxWSFKkos+42XC9S0+I9hF0+2/zfq0FhWDUW72JVOzw+k+bNqsrEjyQE8S
GMW3StPjGHA6LeWUNmHRCc14rwJxqDqieCkZguXSTJur70brda13CVDNm9aNpTDA
XR7u3puJXgjn5epFnLQU2t/Umy2irWAUqgm+TRQhAoGAOyNCmoq4p8k6JUnQWZM9
AJEWMf7vzss2S4PbFvDV3CE8kcmdIOphvkfv2ZvbO5gRcBKDMmcQP+1lDH1Ie9Kc
jwBdy2upzx7qgW585YLLKLbVqrlIDax+okTdAm45P8BmKfKKRPGumCnTLw2tOjwh
kXZBgv1gxkhlCmJ5Ibuyy18=
-----END PRIVATE KEY-----)"};

class NODISCARD TestTlsServer final : public QTcpServer
{
public:
    TestIdentity identity;

private:
    void incomingConnection(const qintptr descriptor) final
    {
        auto *const socket = new QSslSocket(this);
        socket->setLocalCertificate(QSslCertificate{identity.cert});
        socket->setPrivateKey(QSslKey{identity.key, QSsl::Rsa});
        QVERIFY(socket->setSocketDescriptor(descriptor));
        socket->startServerEncryption();
    }
};

// Refused connections can take several seconds on Windows, where "localhost" is also tried with
// IPv6 first, so this waits longer than the default of 5 seconds.
template<typename Predicate>
NODISCARD bool waitFor(Predicate &&predicate)
{
    return QTest::qWaitFor(std::forward<Predicate>(predicate), 20000);
}

struct NODISCARD TestSocketOutputs final : public MumeSocketOutputs
{
    int connected = 0;
    int warnings = 0;
    int errors = 0;
    std::vector<RejectedCertificate> rejected;

private:
    void virt_onConnected() final { ++connected; }
    void virt_onDisconnected() final {}
    void virt_onSocketWarning(const AnsiWarningMessage &) final { ++warnings; }
    void virt_onSocketError(const QString &) final { ++errors; }
    void virt_onSocketStatus(const QString &) final {}
    void virt_onCertificateRejected(const RejectedCertificate &cert) final
    {
        rejected.push_back(cert);
    }
    void virt_onProcessMudStream(const TelnetIacBytes &) final {}
    void virt_onLog(const QString &) final {}
};

} // namespace

void TestProxy::initTestCase()
{
    setEnteredMain(); // required by getConfig()
}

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

void TestProxy::charLoginTest()
{
    const QString name = "Gandalf";
    const QString password = R"(a"b\c%1%2, "x": "y)" + QString(QChar(0xE9));
    const GmcpMessage msg = GmcpUtils::makeCharLoginMessage(name, password);
    QVERIFY(msg.isCharLogin());
    const QByteArray raw = msg.toRawBytes();
    const QByteArray prefix = "Char.Login ";
    QVERIFY(raw.startsWith(prefix));
    const QJsonObject obj = QJsonDocument::fromJson(raw.mid(prefix.size())).object();
    QCOMPARE(obj.size(), 2);
    QCOMPARE(obj["name"].toString(), name);
    QCOMPARE(obj["password"].toString(), password);
}

void TestProxy::liveMumeTest()
{
    QVERIFY(isLiveMume("mume.org", 4242));
    QVERIFY(isLiveMume("MUME.org.", 4242));
    QVERIFY(isLiveMume("www.mume.org", 4242));
    QVERIFY(!isLiveMume("mume.org", 4243));
    QVERIFY(!isLiveMume("localhost", 4242));
    QVERIFY(!isLiveMume("notmume.org", 4242));
}

void TestProxy::webSocketUrlTest()
{
    QVERIFY(!parseWebSocketUrl(getDefaultWebSocketUrl("mume.org", 4242)).isEmpty());
    // a test server must never fall back to the live game
    QCOMPARE(getDefaultWebSocketUrl("mume.org", 4242), QString{"wss://mume.org/ws-play/"});
    QCOMPARE(makeWebSocketUrl("::1").toString(), QString{"wss://[::1]/ws-play/"});
    QVERIFY(getDefaultWebSocketUrl("mume.org", 4243).isEmpty());
    QVERIFY(getDefaultWebSocketUrl("localhost", 4242).isEmpty());

    QCOMPARE(parseWebSocketUrl(" wss://mume.org:444/ws-test/ ").port(), 444);
    for (const char *const bad :
         {"", "mume.org", "ws://mume.org/", "https://mume.org/", "wss://", "wss://a:b@mume.org/"}) {
        QVERIFY2(parseWebSocketUrl(bad).isEmpty(), bad);
    }
}

void TestProxy::certificateTest()
{
    if (QSslSocket::activeBackend() != "openssl") {
        QSKIP("The local TLS server is only tested with the OpenSSL backend");
    }

    TestTlsServer server;
    server.identity = identityA;
    QVERIFY(server.listen(QHostAddress::LocalHost));

    auto &settings = setConfig().connection;
    settings.remoteServerName = "localhost";
    settings.remotePort = server.serverPort();

    TestSocketOutputs outputs;
    MumeFallbackSocket socket{nullptr, outputs};
    QVERIFY(!socket.canConnectUnverified());
    QVERIFY(!socket.isVerified());

    // the default is to refuse
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.rejected.size() == size_t{1}; }));
    QCOMPARE(outputs.rejected[0].sha256,
             QSslCertificate{identityA.cert}.digest(QCryptographicHash::Sha256));
    QCOMPARE(outputs.connected, 0);
    QCOMPARE(outputs.errors, 0);
    QVERIFY(!socket.isVerified());

    // accepting it is prevented by a setting that's on by default
    QVERIFY(Configuration::ConnectionSettings{}.requireVerified);
    settings.requireVerified = true;
    QVERIFY(!socket.canConnectUnverified());
    settings.requireVerified = false;
    QVERIFY(socket.canConnectUnverified());

    // the choice doesn't apply to another server
    settings.remoteServerName = "mume.org";
    QVERIFY(!socket.canConnectUnverified());
    settings.remoteServerName = "localhost";

    // the same certificate is accepted, but it's still not verified
    socket.connectToHostUnverified();
    QVERIFY(waitFor([&]() { return outputs.connected == 1; }));
    QCOMPARE(outputs.warnings, 1);
    QVERIFY(!socket.isVerified());
    QVERIFY(!socket.canConnectUnverified());
    socket.disconnectFromHost();

    // the choice isn't remembered
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.rejected.size() == size_t{2}; }));
    QCOMPARE(outputs.connected, 1);

    // changing the settings doesn't affect an attempt that's already in progress
    socket.connectToHost();
    settings.remotePort = 1;
    QVERIFY(waitFor([&]() { return outputs.rejected.size() == size_t{3}; }));
    QCOMPARE(outputs.rejected[2].port, server.serverPort());
    QVERIFY(!socket.canConnectUnverified());
    settings.remotePort = server.serverPort();
    QVERIFY(socket.canConnectUnverified());

    // a different certificate is refused
    server.identity = identityB;
    socket.connectToHostUnverified();
    QVERIFY(waitFor([&]() { return outputs.rejected.size() == size_t{4}; }));
    QCOMPARE(outputs.rejected[3].sha256,
             QSslCertificate{identityB.cert}.digest(QCryptographicHash::Sha256));
    QCOMPARE(outputs.connected, 1);
    QCOMPARE(outputs.errors, 0);

    // a trusted certificate is verified
    auto sslConfig = QSslConfiguration::defaultConfiguration();
    const auto oldConfig = sslConfig;
    sslConfig.addCaCertificate(QSslCertificate{identityB.cert});
    QSslConfiguration::setDefaultConfiguration(sslConfig);
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.connected == 2; }));
    QVERIFY(socket.isVerified());
    QCOMPARE(outputs.warnings, 1);
    QSslConfiguration::setDefaultConfiguration(oldConfig);
}

void TestProxy::webSocketFallbackTest()
{
#ifdef MMAPPER_NO_WEBSOCKET
    QSKIP("Built without WebSocket support");
#else
    if (QSslSocket::activeBackend() != "openssl") {
        QSKIP("The local TLS server is only tested with the OpenSSL backend");
    }

    QWebSocketServer server{"test", QWebSocketServer::SecureMode};
    auto serverConfig = QSslConfiguration::defaultConfiguration();
    serverConfig.setLocalCertificate(QSslCertificate{identityA.cert});
    serverConfig.setPrivateKey(QSslKey{identityA.key, QSsl::Rsa});
    server.setSslConfiguration(serverConfig);
    QVERIFY(server.listen(QHostAddress::LocalHost));

    // find a port that refuses connections
    QTcpServer unused;
    QVERIFY(unused.listen(QHostAddress::LocalHost));
    auto &settings = setConfig().connection;
    settings.remoteServerName = "localhost";
    settings.remotePort = unused.serverPort();
    unused.close();

    TestSocketOutputs outputs;
    MumeFallbackSocket socket{nullptr, outputs};

    // there's no default fallback for this server
    settings.webSocketUrl.clear();
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.errors == 1; }));
    QCOMPARE(outputs.connected, 0);

    // the fallback's certificate has to be valid
    settings.webSocketUrl = QString("wss://localhost:%1/test/").arg(server.serverPort());
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.errors == 2; }));
    QCOMPARE(outputs.connected, 0);

    const auto oldConfig = QSslConfiguration::defaultConfiguration();
    auto sslConfig = oldConfig;
    sslConfig.addCaCertificate(QSslCertificate{identityA.cert});
    QSslConfiguration::setDefaultConfiguration(sslConfig);
    socket.connectToHost();
    // the fallback belongs to the server that this attempt started with
    settings.webSocketUrl = "wss://localhost:1/other/";
    QVERIFY(!socket.isVerified());
    QVERIFY(waitFor([&]() { return outputs.connected == 1; }));
    QCOMPARE(outputs.errors, 2);
    QVERIFY(socket.isVerified());
    socket.disconnectFromHost();
    QVERIFY(waitFor([&]() { return !socket.isVerified(); }));

    // there's no reason to offer an unencrypted connection if the fallback was encrypted
    QTcpServer plain;
    connect(&plain, &QTcpServer::newConnection, &plain, [&plain]() {
        while (auto *const client = plain.nextPendingConnection()) {
            client->write("Welcome\r\n");
        }
    });
    QVERIFY(plain.listen(QHostAddress::LocalHost));
    settings.remotePort = plain.serverPort();
    settings.webSocketUrl = QString("wss://localhost:%1/test/").arg(server.serverPort());
    settings.tlsEncryption = false;
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.connected == 2; }));
    QVERIFY(!socket.shouldOfferUnencrypted());
    socket.disconnectFromHost();
    settings.tlsEncryption = true;

    QSslConfiguration::setDefaultConfiguration(oldConfig);
    settings.webSocketUrl.clear();
#endif
}

void TestProxy::unencryptedTest()
{
    if (!QSslSocket::supportsSsl()) {
        QSKIP("Built without TLS support");
    }

    // a server that isn't using encryption
    QTcpServer server;
    // only from the latest connection; data from earlier ones may still arrive late
    QByteArray received;
    const QTcpSocket *latest = nullptr;
    connect(&server, &QTcpServer::newConnection, &server, [&server, &received, &latest]() {
        while (auto *const socket = server.nextPendingConnection()) {
            latest = socket;
            received.clear();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, &received, &latest]() {
                const QByteArray data = socket->readAll();
                if (socket == latest) {
                    received += data;
                }
            });
            socket->write("Welcome\r\n");
        }
    });
    QVERIFY(server.listen(QHostAddress::LocalHost));

    auto &settings = setConfig().connection;
    // not "localhost", because Qt gets stuck on macOS if its IPv6 address refuses the connection
    settings.remoteServerName = "127.0.0.1";
    settings.remotePort = server.serverPort();
    settings.webSocketUrl.clear();

    TestSocketOutputs outputs;
    MumeFallbackSocket socket{nullptr, outputs};

#ifndef Q_OS_WIN
    QVERIFY(!io::isConnected(server.socketDescriptor()));
#endif

    // encryption is always attempted, and there's no automatic fallback
    for (const bool required : {true, false}) {
        settings.tlsEncryption = required;
        outputs.errors = 0;
        socket.connectToHost();
        QVERIFY(waitFor([&]() { return outputs.errors == 1; }));
        QCOMPARE(outputs.connected, 0);
        QCOMPARE(socket.shouldOfferUnencrypted(), !required);
    }

    outputs.warnings = 0;
    socket.connectToHostUnencrypted();
    QVERIFY(waitFor([&]() { return outputs.connected == 1; }));
    QCOMPARE(outputs.warnings, 1);
    QVERIFY(!socket.isVerified());
    socket.sendToMud(TelnetIacBytes{QByteArray{"hello"}});
    std::ignore = waitFor([&]() { return received == QByteArray{"hello"}; });
    QCOMPARE(received, QByteArray{"hello"});
    socket.disconnectFromHost();

    // an unreachable server isn't a reason to offer it
    server.close();
    outputs.errors = 0;
    socket.connectToHost();
    QVERIFY(waitFor([&]() { return outputs.errors == 1; }));
    QVERIFY(!socket.shouldOfferUnencrypted());
    settings.tlsEncryption = true;
}

QTEST_MAIN(TestProxy)
