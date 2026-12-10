// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "testcomms.h"

#include "../src/comms/CommTracker.h"
#include "../src/observer/gameobserver.h"
#include "../src/proxy/GmcpMessage.h"

#include <QtTest/QtTest>

namespace { // anonymous

// Captured from MUME on 2026-12-07; player names changed.
const char *const commChannelList
    = R"(Comm.Channel.List [{"caption":"Tales","command":"narrate","name":"tales"},)"
      R"({"caption":"Whispers","command":"whisper","name":"whispers"},)"
      R"({"caption":"Tells","command":"tell","name":"tells"},)"
      R"({"caption":"Prayers","command":"pray","name":"prayers"},)"
      R"({"caption":"Songs","command":"sing","name":"songs"},)"
      R"({"caption":"Questions","command":"ask","name":"questions"},)"
      R"({"caption":"Says","command":"say","name":"says"},)"
      R"({"caption":"Socials","command":"smile","name":"socials"},)"
      R"({"caption":"Emotes","command":"emote","name":"emotes"},)"
      R"({"caption":"Yells","command":"yell","name":"yells"}])";

const char *const commTexts[] = {
    R"(Comm.Channel.Text {"channel":"says","talker":"you","text":"test"})",
    R"(Comm.Channel.Text {"channel":"questions","destination":"a pack horse","talker":"you",)"
    R"("text":"who are u"})",
    R"(Comm.Channel.Text {"channel":"whispers","destination":"a village guard","talker":"you",)"
    R"("text":"hi"})",
    R"(Comm.Channel.Text {"channel":"yells","talker":"you","text":"anyone here?"})",
    R"(Comm.Channel.Text {"channel":"tells","destination":"Fredegar","talker":"you",)"
    R"("text":"can you reply to me? its for a gmcp test"})",
    R"(Comm.Channel.Text {"channel":"tells","talker":"Fredegar","talker-type":"player",)"
    R"("text":"\u001b[3mFredegar\u001b[0m tells you 'no'"})",
    R"(Comm.Channel.Text {"channel":"tells","talker":"the steward","talker-type":"npc",)"
    R"("text":"The \u001b[3msteward\u001b[0m tells you 'It will cost you \u001b[32m21\u001b[0m )"
    R"(gold coins, \u001b[32m18\u001b[0m silver pennies, and \u001b[32m57\u001b[0m copper )"
    R"(pennies per day.'"})",
};

struct NODISCARD CommCapture final
{
    std::vector<std::vector<CommChannel>> channelUpdates;
    std::vector<CommMessage> messages;

    explicit CommCapture(CommTracker &tracker)
    {
        QObject::connect(&tracker,
                         &CommTracker::sig_updatedChannels,
                         [this](const std::vector<CommChannel> &x) { channelUpdates.push_back(x); });
        QObject::connect(&tracker, &CommTracker::sig_receivedMessage, [this](const CommMessage &x) {
            messages.push_back(x);
        });
    }
};

void sendGmcp(GameObserver &observer, const char *const raw)
{
    observer.observeSentToUserGmcp(GmcpMessage::fromRawBytes(QByteArray{raw}));
}

} // namespace

void TestComms::testCommTrackerChannels()
{
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommCapture capture{tracker};

    sendGmcp(observer, commChannelList);

    QCOMPARE(capture.channelUpdates.size(), size_t{1});
    const auto &channels = tracker.getChannels();
    QCOMPARE(channels, capture.channelUpdates.front());
    QCOMPARE(channels.size(), size_t{10});
    QCOMPARE(channels.front(), (CommChannel{"tales", "Tales", "narrate"}));
    QCOMPARE(channels[2], (CommChannel{"tells", "Tells", "tell"}));
    QCOMPARE(channels.back(), (CommChannel{"yells", "Yells", "yell"}));

    // players see the command they type, or the caption if there is none
    QCOMPARE(channels.front().getLabel(), QString{"narrate"});
    QCOMPARE((CommChannel{"tales", "Tales", ""}).getLabel(), QString{"Tales"});

    // a new list replaces the old one; a missing caption falls back to the name
    sendGmcp(observer, R"(Comm.Channel.List [{"name":"tales"},{"caption":"No name"}])");
    QCOMPARE(capture.channelUpdates.size(), size_t{2});
    QCOMPARE(tracker.getChannels(), (std::vector<CommChannel>{{"tales", "tales", ""}}));

    // a name listed twice gives one channel, the first one
    sendGmcp(observer,
             R"(Comm.Channel.List [{"name":"tales","command":"narrate"},{"name":"tales"}])");
    QCOMPARE(tracker.getChannels(), (std::vector<CommChannel>{{"tales", "tales", "narrate"}}));
}

void TestComms::testCommTrackerMessages()
{
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommCapture capture{tracker};

    for (const char *const raw : commTexts) {
        sendGmcp(observer, raw);
    }
    QCOMPARE(capture.messages.size(), std::size(commTexts));
    QVERIFY(capture.channelUpdates.empty());

    // sent by the player: talker "you", bare text, destination when there is one
    const CommMessage &say = capture.messages[0];
    QCOMPARE(say.channel, QString{"says"});
    QVERIFY(say.isFromYou());
    QCOMPARE(say.text, QString{"test"});
    QVERIFY(!say.destination.has_value());
    QVERIFY(say.talkerType == CommTalkerTypeEnum::NONE);

    const CommMessage &whisper = capture.messages[2];
    QCOMPARE(whisper.channel, QString{"whispers"});
    QCOMPARE(whisper.destination, std::optional<QString>{"a village guard"});

    // received: full sentence with ANSI codes, kept as sent
    const CommMessage &tell = capture.messages[5];
    QCOMPARE(tell.channel, QString{"tells"});
    QVERIFY(!tell.isFromYou());
    QCOMPARE(tell.talker, QString{"Fredegar"});
    QVERIFY(tell.talkerType == CommTalkerTypeEnum::PLAYER);
    QCOMPARE(tell.text, QString{"\x1b[3mFredegar\x1b[0m tells you 'no'"});

    const CommMessage &npc = capture.messages[6];
    QCOMPARE(npc.talker, QString{"the steward"});
    QVERIFY(npc.talkerType == CommTalkerTypeEnum::NPC);
    QVERIFY(npc.text.contains("\x1b[32m21\x1b[0m"));
}

void TestComms::testCommTrackerIgnoresBadInput()
{
    QVERIFY(CommTracker::toTalkerType("ally") == CommTalkerTypeEnum::ALLY);
    QVERIFY(CommTracker::toTalkerType("neutral") == CommTalkerTypeEnum::NEUTRAL);
    QVERIFY(CommTracker::toTalkerType("enemy") == CommTalkerTypeEnum::ENEMY);
    QVERIFY(CommTracker::toTalkerType("") == CommTalkerTypeEnum::NONE);
    QVERIFY(CommTracker::toTalkerType("dragon") == CommTalkerTypeEnum::OTHER);

    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommCapture capture{tracker};

    sendGmcp(observer, R"(Comm.Channel.Text {"talker":"you","text":"no channel"})");
    sendGmcp(observer, R"(Comm.Channel.Text {"channel":"says","talker":"you"})");
    sendGmcp(observer, R"(Comm.Channel.Text ["says","you","array"])");
    sendGmcp(observer, R"(Comm.Channel.Text)");
    sendGmcp(observer, R"(Comm.Channel.List {"name":"tales"})");
    sendGmcp(observer, R"(Char.Name {"name":"Fredegar"})");
    QVERIFY(capture.messages.empty());
    QVERIFY(capture.channelUpdates.empty());
    QVERIFY(tracker.getChannels().empty());

    sendGmcp(observer, R"(Comm.Channel.Text {"channel":"tales","talker-type":"dragon","text":"x"})");
    QCOMPARE(capture.messages.size(), size_t{1});
    QVERIFY(capture.messages.front().talkerType == CommTalkerTypeEnum::OTHER);
    QVERIFY(capture.messages.front().talker.isEmpty());
}

void TestComms::testCommTrackerQuotedWords()
{
    const auto words = [](const char *const text, const char *const talker = "") {
        return CommTracker::extractQuotedWords(QString{text}, QString{talker});
    };
    using Opt = std::optional<QString>;

    // captured lines: ANSI before the quote is carried over, ANSI inside is kept
    QCOMPARE(words("\x1b[3mFredegar\x1b[0m tells you 'no'"), Opt{"\x1b[3m\x1b[0mno"});
    QCOMPARE(words("The \x1b[3msteward\x1b[0m tells you 'It costs \x1b[32m21\x1b[0m gold.'"),
             Opt{"\x1b[3m\x1b[0mIt costs \x1b[32m21\x1b[0m gold."});

    // a colour for the whole sentence still applies to the words
    QCOMPARE(words("\x1b[33mBilbo narrates 'hello there'\x1b[0m"),
             Opt{"\x1b[33mhello there\x1b[0m"});

    // apostrophes in names or in the words don't confuse it
    QCOMPARE(words("Gandalf's horse tells you 'it's late'"), Opt{"it's late"});
    QCOMPARE(words("Bilbo says 'they said 'no''"), Opt{"they said 'no'"});
    QCOMPARE(words("Bilbo says 'hi'  \r\n"), Opt{"hi"});

    // words in another language: the language follows the words
    QCOMPARE(words("The Gatekeeper says 'The vinegite is upen! Stop bothering me!' in Beorning."),
             Opt{"The vinegite is upen! Stop bothering me! (Beorning)"});
    QCOMPARE(words("Bilbo says 'hi' in Black Speech."), Opt{"hi (Black Speech)"});
    QCOMPARE(words("\x1b[33mBilbo says 'hi' in Westron.\x1b[0m"),
             Opt{"\x1b[33mhi\x1b[0m (Westron)"});
    QCOMPARE(words("Bilbo says 'hi' in beorning."), Opt{});
    QCOMPARE(words("Bilbo says 'hi' in the dark."), Opt{});
    QCOMPARE(words("Bilbo says 'hi' in Westron"), Opt{});
    QCOMPARE(words("Bilbo says ' in Westron."), Opt{});

    // a quoted phrase in the talker's name is not the opening quote
    QCOMPARE(words("The 'Prancing' pony says 'welcome'", "the 'Prancing' pony"), Opt{"welcome"});
    QCOMPARE(words("\x1b[3mThe 'Prancing' pony\x1b[0m says 'it's 'fine''", "the 'Prancing' pony"),
             Opt{"\x1b[3m\x1b[0mit's 'fine'"});
    QCOMPARE(words("Someone says 'welcome'", "the 'Prancing' pony"), Opt{});

    // no usable quotes: the caller shows MUME's full text
    QCOMPARE(words("Bilbo waves happily."), Opt{});
    QCOMPARE(words("Bilbo smiles at you."), Opt{});
    QCOMPARE(words("Bilbo tells you: no"), Opt{});
    QCOMPARE(words("Bilbo tells you 'no' loudly."), Opt{});
    QCOMPARE(words("Bilbo tells you 'no"), Opt{});
    QCOMPARE(words("Bilbo tells you ''"), Opt{});
    QCOMPARE(words("Bilbo tells you '   '"), Opt{});
    QCOMPARE(words("'"), Opt{});
    QCOMPARE(words(""), Opt{});

    // CommMessage::words: received lines are shortened, own lines and emotes are kept
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommCapture capture{tracker};
    for (const char *const raw : commTexts) {
        sendGmcp(observer, raw);
    }
    sendGmcp(observer,
             R"(Comm.Channel.Text {"channel":"emotes","talker":"Bilbo","text":"Bilbo waves."})");
    sendGmcp(observer,
             R"(Comm.Channel.Text {"channel":"says","talker":"you","text":"it's 'quoted'"})");

    QCOMPARE(capture.messages.size(), std::size(commTexts) + 2);
    QCOMPARE(capture.messages[0].words, QString{"test"});
    QCOMPARE(capture.messages[5].words, QString{"\x1b[3m\x1b[0mno"});
    QCOMPARE(capture.messages[7].words, QString{"Bilbo waves."});
    QCOMPARE(capture.messages[8].words, QString{"it's 'quoted'"});
}

QTEST_MAIN(TestComms)
