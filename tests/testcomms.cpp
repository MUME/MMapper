// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "testcomms.h"

#include "../src/comms/ChannelColors.h"
#include "../src/comms/CommLogFilterModel.h"
#include "../src/comms/CommLogFormat.h"
#include "../src/comms/CommLogModel.h"
#include "../src/comms/CommLogView.h"
#include "../src/comms/CommTabModel.h"
#include "../src/comms/CommTracker.h"
#include "../src/comms/CommunicationsWidget.h"
#include "../src/configuration/configuration.h"
#include "../src/global/AnsiTextUtils.h"
#include "../src/global/tests.h"
#include "../src/observer/gameobserver.h"
#include "../src/preferences/communicationspanelpage.h"
#include "../src/proxy/GmcpMessage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QScopeGuard>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolButton>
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

// Settings saved by the tests go to a file of their own, not the user's.
void TestComms::initTestCase()
{
    static const QTemporaryDir dir;
    QFile profile{dir.filePath("mmapper.ini")};
    QVERIFY(profile.open(QIODevice::WriteOnly));
    // Closed again: saving replaces the file, which Windows refuses while it is open.
    profile.close();
    qputenv("MMAPPER_PROFILE_PATH", profile.fileName().toUtf8());
}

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

void TestComms::testLogModel()
{
    const QDateTime before = QDateTime::currentDateTime();
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommLogModel model;
    QObject::connect(&tracker,
                     &CommTracker::sig_receivedMessage,
                     &model,
                     &CommLogModel::slot_addMessage);

    // the log starts empty: the panel is only about channels
    QCOMPARE(model.rowCount(), 0);

    for (const char *const raw : commTexts) {
        sendGmcp(observer, raw);
    }
    const int rows = static_cast<int>(std::size(commTexts));
    QCOMPARE(model.rowCount(), rows);
    const QDateTime after = QDateTime::currentDateTime();

    // every entry is stamped with the time it was added
    for (int row = 0; row < rows; ++row) {
        const QDateTime time = model.index(row).data(CommLogModel::TimeRole).toDateTime();
        QVERIFY(before <= time && time <= after);
    }

    // a sent whisper
    const QModelIndex whisper = model.index(2);
    QCOMPARE(whisper.data(CommLogModel::ChannelRole).toString(), QString{"whispers"});
    QCOMPARE(whisper.data(CommLogModel::TalkerRole).toString(), QString{"you"});
    QCOMPARE(whisper.data(CommLogModel::DestinationRole).toString(), QString{"a village guard"});
    QVERIFY(whisper.data(CommLogModel::FromYouRole).toBool());
    QCOMPARE(whisper.data(CommLogModel::WordsRole).toString(), QString{"hi"});

    // a received tell: DisplayRole keeps MUME's full text, WordsRole has the words
    const QModelIndex tell = model.index(5);
    QCOMPARE(tell.data(Qt::DisplayRole).toString(),
             QString{"\x1b[3mFredegar\x1b[0m tells you 'no'"});
    QCOMPARE(tell.data(CommLogModel::WordsRole).toString(), QString{"\x1b[3m\x1b[0mno"});
    QCOMPARE(tell.data(CommLogModel::TalkerTypeRole).toInt(),
             static_cast<int>(CommTalkerTypeEnum::PLAYER));
    QVERIFY(!tell.data(CommLogModel::FromYouRole).toBool());
    QVERIFY(!tell.data(CommLogModel::DestinationRole).isValid());
    QVERIFY(!model.index(rows).data().isValid());

    // the oldest lines go beyond the cap
    for (int i = 0; i < CommLogModel::MAX_LINES; ++i) {
        sendGmcp(observer, commTexts[0]);
    }
    QCOMPARE(model.rowCount(), CommLogModel::MAX_LINES);
    QCOMPARE(model.getEntry(0).message.channel, QString{"says"});

    model.clear();
    QCOMPARE(model.rowCount(), 0);
}

namespace { // anonymous

NODISCARD CommMessage makeMessage(const char *const channel,
                                  const char *const talker,
                                  const CommTalkerTypeEnum type = CommTalkerTypeEnum::NONE)
{
    CommMessage message;
    message.channel = channel;
    message.talker = talker;
    message.talkerType = type;
    message.text = message.words = "x";
    return message;
}

NODISCARD std::vector<int> sourceRows(const CommLogFilterModel &filter)
{
    std::vector<int> rows;
    for (int i = 0; i < filter.rowCount(); ++i) {
        rows.push_back(filter.mapToSource(filter.index(i, 0)).row());
    }
    return rows;
}

} // namespace

void TestComms::testLogFilterModel()
{
    CommLogModel model;
    // rows: 0 tell from Bilbo, 1 your tell, 2 a yell, 3 a say
    model.slot_addMessage(makeMessage("tells", "Bilbo"));
    model.slot_addMessage(makeMessage("tells", "you"));
    model.slot_addMessage(makeMessage("yells", "Bilbo"));
    model.slot_addMessage(makeMessage("says", "you"));
    QCOMPARE(model.rowCount(), 4);

    // a new filter is an "All" tab without channels
    CommLogFilterModel all;
    all.setSourceModel(&model);
    QVERIFY(all.isAllTab());
    QCOMPARE(sourceRows(all), (std::vector<int>{}));

    all.showAll({"tells", "says"});
    QCOMPARE(sourceRows(all), (std::vector<int>{0, 1, 3}));

    all.setShowOwnMessages(false);
    QCOMPARE(sourceRows(all), (std::vector<int>{0}));

    // a channel tab shows only its channel
    CommLogFilterModel tells;
    tells.setSourceModel(&model);
    tells.showChannel("tells");
    QVERIFY(!tells.isAllTab());
    QCOMPARE(sourceRows(tells), (std::vector<int>{0, 1}));
    tells.setShowOwnMessages(false);
    QCOMPARE(sourceRows(tells), (std::vector<int>{0}));

    // new rows are filtered as they arrive
    model.slot_addMessage(makeMessage("tells", "Bilbo"));
    model.slot_addMessage(makeMessage("tales", "Bilbo"));
    QCOMPARE(sourceRows(tells), (std::vector<int>{0, 4}));
    QCOMPARE(sourceRows(all), (std::vector<int>{0, 4}));

    model.clear();
    QCOMPARE(tells.rowCount(), 0);
    QCOMPARE(all.rowCount(), 0);
}

void TestComms::testLogFormat()
{
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommCapture capture{tracker};
    for (const char *const raw : commTexts) {
        sendGmcp(observer, raw);
    }
    sendGmcp(observer,
             R"(Comm.Channel.Text {"channel":"emotes","talker":"Bilbo","text":"Bilbo waves."})");
    sendGmcp(
        observer,
        R"(Comm.Channel.Text {"channel":"tales","talker":"Bilbo","talker-type":"enemy","text":"Bilbo narrates 'hi\r\nthere'"})");

    const auto line = [&capture](const size_t i, const QString &label = {}) {
        return CommLogFormat::formatMessage(capture.messages.at(i), label);
    };
    const QString reset = "\x1b[0m";

    // your own messages
    QCOMPARE(line(0), "[You]: test" + reset);
    QCOMPARE(line(2), "[You -> a village guard]: hi" + reset);
    // received: the talker in its colour, then the words
    QCOMPARE(line(5), "[\x1b[1mFredegar\x1b[0m]: \x1b[3m\x1b[0mno" + reset);
    QVERIFY(line(6).startsWith("[The steward]: \x1b[3m\x1b[0mIt will cost you \x1b[32m21"));
    // emotes stay as MUME wrote them
    QCOMPARE(line(7), "Bilbo waves." + reset);
    // one line per message; the "All" tab puts the channel in front
    QCOMPARE(line(8, "narrate"), "[narrate] [\x1b[33mBilbo\x1b[0m]: hi  there" + reset);
    // a channel colour colours the whole line, also after the talker's own colour
    const QString cyan = "\x1b[36m";
    QCOMPARE(CommLogFormat::formatMessage(capture.messages.at(8), "narrate", cyan),
             cyan + "[narrate] [\x1b[33mBilbo" + reset + cyan + "]: hi  there" + reset);

    QVERIFY(CommLogFormat::getTalkerColor(CommTalkerTypeEnum::NPC).isEmpty());
    QCOMPARE(CommLogFormat::getTalkerColor(CommTalkerTypeEnum::ALLY), QString{"\x1b[32m"});
}

void TestComms::testLogView()
{
    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    CommLogModel model;
    QObject::connect(&tracker,
                     &CommTracker::sig_receivedMessage,
                     &model,
                     &CommLogModel::slot_addMessage);

    CommLogFilterModel allFilter;
    allFilter.setSourceModel(&model);
    CommLogFilterModel tellsFilter;
    tellsFilter.setSourceModel(&model);
    tellsFilter.showChannel("tells");
    CommLogView all{allFilter, QFont{}, mmqt::AnsiHtmlDefaults{}, nullptr};
    CommLogView tells{tellsFilter, QFont{}, mmqt::AnsiHtmlDefaults{}, nullptr};

    const auto lines = [](CommLogView &view) {
        QString text = view.getTextEdit().toPlainText();
        if (text.endsWith('\n')) {
            text.chop(1);
        }
        return text.isEmpty() ? QStringList{} : text.split('\n');
    };
    // one document block per shown row, plus the empty one after the last newline
    const auto inStep = [](CommLogView &view) {
        return view.getTextEdit().document()->blockCount() == view.getFilter().rowCount() + 1;
    };

    QCOMPARE(lines(all), QStringList{});
    QCOMPARE(lines(tells), QStringList{});

    sendGmcp(observer, commTexts[5]); // Fredegar tells you 'no'
    sendGmcp(observer, commTexts[0]); // you say 'test'

    // ANSI codes are rendered, not shown
    QCOMPARE(lines(tells), QStringList{"[Fredegar]: no"});
    QCOMPARE(lines(all), QStringList{});

    allFilter.showAll({"tells", "says"}, {{"tells", "tell"}, {"says", "say"}});
    QCOMPARE(lines(all), (QStringList{"[tell] [Fredegar]: no", "[say] [You]: test"}));

    // an empty label shows no tag
    allFilter.showAll({"tells", "says"}, {{"tells", ""}, {"says", ""}});
    QCOMPARE(lines(all), (QStringList{"[Fredegar]: no", "[You]: test"}));
    allFilter.showAll({"tells", "says"}, {{"tells", "tell"}, {"says", "say"}});

    // asking again for the same is no reason to redraw a long log
    QSignalSpy redrawn{all.getTextEdit().document(), &QTextDocument::contentsChanged};
    allFilter.showAll({"tells", "says"}, {{"tells", "tell"}, {"says", "say"}});
    QSignalSpy tellsRedrawn{tells.getTextEdit().document(), &QTextDocument::contentsChanged};
    tellsFilter.showChannel("tells");
    QCOMPARE(redrawn.count(), 0);
    QCOMPARE(tellsRedrawn.count(), 0);

    // the line cap removes rows from the top of every view
    for (int i = 0; i < CommLogModel::MAX_LINES; ++i) {
        sendGmcp(observer, commTexts[5]);
    }
    QCOMPARE(model.rowCount(), CommLogModel::MAX_LINES);
    QCOMPARE(tells.getFilter().rowCount(), CommLogModel::MAX_LINES);
    QCOMPARE(all.getFilter().rowCount(), CommLogModel::MAX_LINES);
    QVERIFY(inStep(tells));
    QVERIFY(inStep(all));
    QCOMPARE(lines(all).front(), QString{"[tell] [Fredegar]: no"});

    model.clear();
    QCOMPARE(lines(tells), QStringList{});
    QCOMPARE(lines(all), QStringList{});
    QVERIFY(inStep(tells));
    QVERIFY(inStep(all));
}

// Only the in-memory settings are changed, never saved; the guard reads the saved ones back.
NODISCARD static auto changeSettingsForTest()
{
    setEnteredMain();
    return qScopeGuard([]() { setConfig().read(); });
}

void TestComms::testChannelSettings()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    int notified = 0;
    ChangeMonitor::Lifetime lifetime;
    settings.registerChangeCallback(lifetime, [&notified]() { ++notified; });

    // channels keep MUME's order; a channel without a command or caption shows its name
    QCOMPARE(settings.getChannelLabel("test-unknown"), QString{"test-unknown"});
    settings.setChannelNames(ChannelNameEnum::COMMAND);
    notified = 0;
    const auto before = settings.getKnownChannels().size();
    settings.rememberChannels({{"test-tales", "narrate", "Tales"}, {"test-tells", "tell", "Tells"}});
    QCOMPARE(notified, 1);
    QCOMPARE(settings.getKnownChannels().mid(before), (QStringList{"test-tales", "test-tells"}));
    QCOMPARE(settings.getChannelLabel("test-tells"), QString{"tell"});

    // the same list again changes nothing; a new command or channel does,
    // and a message's channel (no command, no caption) keeps what is known
    settings.rememberChannels({{"test-tales", "narrate", "Tales"}, {"test-tells", "tell", "Tells"}});
    QCOMPARE(notified, 1);
    settings.rememberChannels({{"test-tells", "", ""}, {"test-socials", "smile", "Socials"}});
    QCOMPARE(notified, 2);
    QCOMPARE(settings.getChannelLabel("test-tells"), QString{"tell"});
    QCOMPARE(settings.getKnownChannels().mid(before),
             (QStringList{"test-tales", "test-tells", "test-socials"}));

    // tab names: MUME's command or its caption, falling back to the other one
    settings.rememberChannels({{"test-nocommand", "", "No command"}});
    QCOMPARE(settings.getChannelLabel("test-nocommand"), QString{"No command"});
    settings.setChannelNames(ChannelNameEnum::CAPTION);
    QCOMPARE(settings.getChannelLabel("test-tales"), QString{"Tales"});
    settings.setChannelNames(ChannelNameEnum::COMMAND);
    notified = 0;

    // the player's name wins; empty or the default name removes it
    settings.setChannelLabel("test-socials", " socials ");
    QCOMPARE(notified, 1);
    QCOMPARE(settings.getChannelLabel("test-socials"), QString{"socials"});
    QCOMPARE(settings.getDefaultChannelLabel("test-socials"), QString{"smile"});
    settings.setChannelNames(ChannelNameEnum::CAPTION);
    QCOMPARE(settings.getChannelLabel("test-socials"), QString{"socials"});
    settings.setChannelLabel("test-socials", "Socials");
    QVERIFY(!settings.isChannelRenamed("test-socials"));
    settings.setChannelNames(ChannelNameEnum::COMMAND);
    settings.setChannelLabel("test-socials", "socials");
    QVERIFY(settings.isChannelRenamed("test-socials"));
    settings.setChannelLabel("test-socials", "");
    QVERIFY(!settings.isChannelRenamed("test-socials"));
    QCOMPARE(settings.getChannelLabel("test-socials"), QString{"smile"});

    // a channel gets its tab once it has had a message
    QVERIFY(!settings.isChannelHeard("test-tells"));
    notified = 0;
    settings.setChannelHeard("test-tells");
    settings.setChannelHeard("test-tells");
    QCOMPARE(notified, 1);
    QVERIFY(settings.isChannelHeard("test-tells"));
}

void TestComms::testCommunicationsPanelPage()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.setChannelNames(ChannelNameEnum::COMMAND);
    settings.rememberChannels({{"test-tales", "narrate", "Tales"}, {"test-tells", "tell", "Tells"}});
    settings.setChannelTabShown("test-tells", false);
    settings.setChannelShownInAll("test-tales", true);
    settings.setShowOwnChannelMessages(true);

    CommunicationsPanelPage page{nullptr};
    page.slot_loadConfig();
    QTableWidget &table = page.getChannelTable();
    const int tales = static_cast<int>(settings.getKnownChannels().indexOf("test-tales"));
    const int tells = static_cast<int>(settings.getKnownChannels().indexOf("test-tells"));
    QCOMPARE(table.rowCount(), static_cast<int>(settings.getKnownChannels().size()));
    QCOMPARE(table.item(tales, CommunicationsPanelPage::Channel)->text(), QString{"narrate"});
    QCOMPARE(table.item(tells, CommunicationsPanelPage::ShowTab)->checkState(), Qt::Unchecked);
    QCOMPARE(table.item(tales, CommunicationsPanelPage::ShowTab)->checkState(), Qt::Checked);
    QCOMPARE(table.item(tales, CommunicationsPanelPage::ShowInAll)->checkState(), Qt::Checked);

    // ticking a box changes the setting right away
    table.item(tells, CommunicationsPanelPage::ShowTab)->setCheckState(Qt::Checked);
    QVERIFY(settings.isChannelTabShown("test-tells"));
    table.item(tales, CommunicationsPanelPage::ShowInAll)->setCheckState(Qt::Unchecked);
    QVERIFY(!settings.isChannelShownInAll("test-tales"));
    page.getShowOwnMessagesCheckBox().setChecked(false);
    QVERIFY(!settings.getShowOwnChannelMessages());
    settings.setCountUnreadMessages(true);
    page.slot_loadConfig();
    QVERIFY(page.getCountUnreadCheckBox().isChecked());
    page.getCountUnreadCheckBox().setChecked(false);
    QVERIFY(!settings.getCountUnreadMessages());

    // channel colours
    settings.setChannelColors(ChannelColorsEnum::MUME);
    page.slot_loadConfig();
    QComboBox &colors = page.getChannelColorsComboBox();
    QCOMPARE(colors.currentData().toInt(), static_cast<int>(ChannelColorsEnum::MUME));
    colors.setCurrentIndex(colors.findData(static_cast<int>(ChannelColorsEnum::WOW)));
    QVERIFY(settings.getChannelColors() == ChannelColorsEnum::WOW);

    // channel tags in "All"
    settings.setChannelTag(ChannelTagEnum::FULL);
    page.slot_loadConfig();
    QComboBox &tags = page.getChannelTagComboBox();
    QCOMPARE(tags.currentData().toInt(), static_cast<int>(ChannelTagEnum::FULL));
    tags.setCurrentIndex(tags.findData(static_cast<int>(ChannelTagEnum::SHORT)));
    QVERIFY(settings.getChannelTag() == ChannelTagEnum::SHORT);

    // renaming a channel, and back to the default with an empty name
    QTableWidgetItem &talesName = deref(table.item(tales, CommunicationsPanelPage::Channel));
    talesName.setText("stories");
    QCOMPARE(settings.getChannelLabel("test-tales"), QString{"stories"});
    talesName.setText("");
    QCOMPARE(settings.getChannelLabel("test-tales"), QString{"narrate"});
    QCOMPARE(talesName.text(), QString{"narrate"});

    // tab names: the table follows
    QComboBox &names = page.getChannelNamesComboBox();
    names.setCurrentIndex(names.findData(static_cast<int>(ChannelNameEnum::CAPTION)));
    QVERIFY(settings.getChannelNames() == ChannelNameEnum::CAPTION);
    QCOMPARE(table.item(tales, CommunicationsPanelPage::Channel)->text(), QString{"Tales"});
}

void TestComms::testShortChannelTags()
{
    // MUME's channels, by the labels the tabs show
    const QStringList
        labels{"narrate", "whisper", "tell", "pray", "sing", "ask", "say", "smile", "emote", "yell"};
    const auto tags = CommLogFormat::makeShortTags(labels);
    QCOMPARE(tags.size(), labels.size());
    QCOMPARE(tags.value("tell"), QString{"T"});
    QCOMPARE(tags.value("narrate"), QString{"N"});
    QCOMPARE(tags.value("say"), QString{"SA"});
    QCOMPARE(tags.value("sing"), QString{"SI"});
    QCOMPARE(tags.value("smile"), QString{"SM"});

    // a label that is the start of another keeps its whole name
    const auto nested = CommLogFormat::makeShortTags({"tell", "tells", "Tales"});
    QCOMPARE(nested.value("tell"), QString{"TELL"});
    QCOMPARE(nested.value("tells"), QString{"TELLS"});
    QCOMPARE(nested.value("Tales"), QString{"TA"});
    QVERIFY(CommLogFormat::makeShortTags({}).isEmpty());
}

void TestComms::testTalkerTypeFilter()
{
    using CommLogFormat::getTalkerTypeKey;
    QCOMPARE(getTalkerTypeKey(CommTalkerTypeEnum::NPC), QString{"npc"});
    QCOMPARE(getTalkerTypeKey(CommTalkerTypeEnum::PLAYER), QString{"player"});
    QCOMPARE(getTalkerTypeKey(CommTalkerTypeEnum::NONE), QString{"other"});
    QCOMPARE(getTalkerTypeKey(CommTalkerTypeEnum::OTHER), QString{"other"});
    QCOMPARE(CommLogFormat::sortTalkerTypes({"other", "enemy", "bogus", "npc", "player"}),
             (QStringList{"player", "npc", "enemy", "other"}));

    CommLogModel model;
    // rows: 0 npc tale, 1 player tale, 2 your tale, 3 npc tell
    model.slot_addMessage(makeMessage("tales", "Gatekeeper", CommTalkerTypeEnum::NPC));
    model.slot_addMessage(makeMessage("tales", "Bilbo", CommTalkerTypeEnum::PLAYER));
    model.slot_addMessage(makeMessage("tales", "you"));
    model.slot_addMessage(makeMessage("tells", "Sauron", CommTalkerTypeEnum::NPC));

    CommLogFilterModel all;
    all.setSourceModel(&model);
    all.showAll({"tales", "tells"});
    CommLogFilterModel tales;
    tales.setSourceModel(&model);
    tales.showChannel("tales");

    // hiding NPCs on one channel hides them there, in its tab and in "All", but not
    // your own messages or NPCs on other channels
    const QHash<QString, QSet<QString>> hidden{{"tales", {"npc"}}};
    all.setHiddenTalkerTypes(hidden);
    tales.setHiddenTalkerTypes(hidden);
    QCOMPARE(sourceRows(tales), (std::vector<int>{1, 2}));
    QCOMPARE(sourceRows(all), (std::vector<int>{1, 2, 3}));

    // hidden messages stay in the log: showing the type again brings them back
    tales.setHiddenTalkerTypes({});
    QCOMPARE(sourceRows(tales), (std::vector<int>{0, 1, 2}));
}

void TestComms::testTalkerTypeSettings()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.rememberChannels({{"test-tales", "narrate", "Tales"}, {"test-tells", "tell", "Tells"}});
    settings.setTalkerTypeHeard("test-tales", "player");
    settings.setTalkerTypeHeard("test-tales", "npc");
    settings.setTalkerTypeHeard("test-tales", "npc");
    QCOMPARE(settings.getHeardTalkerTypes("test-tales"), (QStringList{"player", "npc"}));
    settings.setTalkerTypeHeard("test-tells", "player");

    QVERIFY(settings.isTalkerTypeShown("test-tales", "npc"));
    settings.setTalkerTypeShown("test-tales", "npc", false);
    QVERIFY(!settings.isTalkerTypeShown("test-tales", "npc"));
    QVERIFY(settings.isTalkerTypeShown("test-tales", "player"));
    QVERIFY(settings.isTalkerTypeShown("test-tells", "npc"));
    settings.setTalkerTypeShown("test-tales", "npc", true);
    QVERIFY(!settings.getHiddenTalkerTypes().contains("test-tales"));

    // the page's "From" button lists only the types the channel has had
    CommunicationsPanelPage page{nullptr};
    page.slot_loadConfig();
    const int tales = static_cast<int>(settings.getKnownChannels().indexOf("test-tales"));
    const int tells = static_cast<int>(settings.getKnownChannels().indexOf("test-tells"));
    QToolButton *const talesFrom = page.getFromButton(tales);
    QToolButton *const tellsFrom = page.getFromButton(tells);
    QVERIFY(talesFrom != nullptr && tellsFrom != nullptr);
    QVERIFY(!tellsFrom->isEnabled()); // only players so far
    QVERIFY(talesFrom->isEnabled());
    QCOMPARE(talesFrom->text(), QString{"Everyone"});
    QVERIFY(talesFrom->menu() == nullptr); // no QMenu::exec(): not available on wasm
    const auto *const fromMenu = talesFrom->findChild<QMenu *>();
    QVERIFY(fromMenu != nullptr);
    const QList<QAction *> actions = fromMenu->actions();
    QCOMPARE(actions.size(), 2);
    QCOMPARE(actions.at(1)->text(), QString{"NPCs"});
    actions.at(1)->setChecked(false);
    QVERIFY(!settings.isTalkerTypeShown("test-tales", "npc"));
    QCOMPARE(talesFrom->text(), QString{"Players"});
}

void TestComms::testChannelColors()
{
    using namespace ChannelColors;

    // MUME's defaults ("change colour" in the game)
    QCOMPARE(getPresetColor(ChannelColorsEnum::MUME, "tales"), QString{"[33m"});
    QCOMPARE(getPresetColor(ChannelColorsEnum::MUME, "tells"), QString{"[32m"});
    QCOMPARE(getPresetColor(ChannelColorsEnum::MUME, "yells"), QString{"[35m"});
    QCOMPARE(getPresetColor(ChannelColorsEnum::MUME, "says"), QString{"[36m"});
    QVERIFY(getPresetColor(ChannelColorsEnum::MUME, "unknown").isEmpty());
    // World of Warcraft's chat colours, e.g. pink whispers
    QCOMPARE(getPresetColor(ChannelColorsEnum::WOW, "tells"), QString{"[38;2;255;128;255m"});
    QVERIFY(getPresetColor(ChannelColorsEnum::NONE, "tells").isEmpty());

    QCOMPARE(toEscape("[32m"), QString{"\x1b[32m"});
    QVERIFY(toEscape("").isEmpty());

    // tab colours: kept where they read well, made darker or lighter where they don't
    const QColor black{Qt::black};
    const QColor white{Qt::white};
    QVERIFY(!getReadableColor("", black).has_value());
    QVERIFY(!getReadableColor("[1m", black).has_value()); // no text colour
    QCOMPARE(getReadableColor("[38;2;255;128;255m", black).value(), QColor(255, 128, 255));
    const QColor yellow = mmqt::toQColor(AnsiColor16Enum::yellow);
    QCOMPARE(getReadableColor("[33m", black).value(), yellow);
    const QColor onWhite = getReadableColor("[33m", white).value();
    QVERIFY(onWhite.lightnessF() < yellow.lightnessF());
    const QColor blue = getReadableColor("[34m", black).value(); // dark blue on black
    QVERIFY(blue.lightnessF() > mmqt::toQColor(AnsiColor16Enum::blue).lightnessF());
    QCOMPARE(getTextColor("[34m").value(), mmqt::toQColor(AnsiColor16Enum::blue));

    // the player's colours win over the preset's; a new preset drops them
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.rememberChannels({{"tells", "tell", "Tells"}, {"tales", "narrate", "Tales"}});
    settings.setChannelColors(ChannelColorsEnum::MUME);
    QCOMPARE(getChannelColor("tells"), QString{"[32m"});
    settings.setCustomChannelColor("tells", "[1;31m");
    QCOMPARE(getChannelColor("tells"), QString{"[1;31m"});
    settings.setCustomChannelColor("tales", ""); // no colour
    QVERIFY(getChannelColor("tales").isEmpty());
    settings.resetChannelColor("tales");
    QCOMPARE(getChannelColor("tales"), QString{"[33m"});

    // the page's "Color" column
    CommunicationsPanelPage page{nullptr};
    page.slot_loadConfig();
    const QStringList &channels = settings.getKnownChannels();
    const int tells = static_cast<int>(channels.indexOf("tells"));
    const int tales = static_cast<int>(channels.indexOf("tales"));
    QCOMPARE(deref(page.getColorButton(tells)).text(), QString{"Changed"});
    QCOMPARE(deref(page.getColorButton(tales)).text(), QString{"Preset"});
    const auto *const menu = deref(page.getColorButton(tells)).findChild<QMenu *>();
    QCOMPARE(deref(menu).actions().size(), 2);
    deref(menu).actions().at(1)->trigger(); // "Use Preset Color"
    QCOMPARE(getChannelColor("tells"), QString{"[32m"});
    // The table is rebuilt from a queued call, which one processEvents() may not reach.
    QVERIFY(QTest::qWaitFor(
        [&]() { return deref(page.getColorButton(tells)).text() == QString{"Preset"}; }));

    settings.setCustomChannelColor("tells", "[1;31m");
    settings.setChannelColors(ChannelColorsEnum::WOW);
    QVERIFY(!settings.getCustomChannelColor("tells").has_value());
}

void TestComms::testTabModel()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.setCountUnreadMessages(true);

    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    int saves = 0;
    CommTabModel tabs{tracker, nullptr, [&saves]() { ++saves; }};

    const auto send = [&observer](const QString &channel, const QString &talker) {
        sendGmcp(observer,
                 QString(R"(Comm.Channel.Text {"channel":"%1","talker":"%2","text":"hi"})")
                     .arg(channel, talker)
                     .toUtf8()
                     .constData());
    };
    const auto unread = [&tabs](const QString &channel) {
        return tabs.index(tabs.findChannel(channel)).data(CommTabModel::UnreadRole).toInt();
    };

    // a channel's first message makes its tab, and counts on it
    QCOMPARE(tabs.findChannel("test-first"), -1);
    settings.setChannelShownInAll("test-first", false);
    send("test-first", "Bilbo");
    QVERIFY(tabs.findChannel("test-first") > 0);
    QCOMPARE(unread("test-first"), 1);
    QCOMPARE(saves, 1);

    // nothing new was heard: nothing to save
    send("test-first", "Bilbo");
    QCOMPARE(unread("test-first"), 2);
    QCOMPARE(saves, 1);

    // your own messages don't count
    send("test-first", "you");
    QCOMPARE(unread("test-first"), 2);

    // looking at the tab reads it, and it doesn't count while shown
    tabs.setCurrentRow(tabs.findChannel("test-first"));
    QCOMPARE(unread("test-first"), 0);
    send("test-first", "Bilbo");
    QCOMPARE(unread("test-first"), 0);

    // messages that "All" shows are seen there
    send("test-second", "Bilbo");
    tabs.setCurrentRow(0);
    QCOMPARE(unread("test-second"), 0);
    send("test-second", "Bilbo");
    QCOMPARE(unread("test-second"), 0);

    // the current tab is kept when tabs change, and "All" is shown if it goes
    tabs.setCurrentRow(tabs.findChannel("test-second"));
    settings.setChannelTabShown("test-first", false);
    QCOMPARE(tabs.findChannel("test-first"), -1);
    QCOMPARE(tabs.getCurrentRow(), tabs.findChannel("test-second"));
    settings.setChannelTabShown("test-second", false);
    QCOMPARE(tabs.getCurrentRow(), 0);

    tabs.clear();
    QCOMPARE(tabs.getLog().rowCount(), 0);
}

// The application creates the models before the panel, so they are destroyed first.
void TestComms::testPanelTeardown()
{
    const auto restore = changeSettingsForTest();
    setConfig().communicationsPanel.setChannelTabShown("test-teardown", true);

    GameObserver observer;
    auto window = std::make_unique<QWidget>();
    auto *const tracker = new CommTracker(observer, window.get());
    auto *const tabs = new CommTabModel(deref(tracker), window.get(), []() {});
    auto *const panel = new CommunicationsWidget(deref(tabs), window.get());
    sendGmcp(observer,
             R"(Comm.Channel.Text {"channel":"test-teardown","talker":"Bilbo","text":"hi"})");
    QVERIFY(tabs->findChannel("test-teardown") > 0);
    panel->findChild<QTabWidget *>()->setCurrentIndex(1);
    QCOMPARE(tabs->getCurrentRow(), 1);
    window.reset(); // ASan would report a use after free
}

void TestComms::testPanelChangeKeepsPendingPreferences()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.setCountUnreadMessages(true);
    settings.setShowOwnChannelMessages(true);
    getConfig().write();

    settings.setCountUnreadMessages(false); // pending in Preferences
    const auto change = [](auto &s) { s.setShowOwnChannelMessages(false); };
    change(settings); // made in the panel
    getConfig().saveCommunicationsPanelChange(change);

    setConfig().read(); // Cancel
    QVERIFY(settings.getCountUnreadMessages());
    QVERIFY(!settings.getShowOwnChannelMessages());

    settings.setShowOwnChannelMessages(true);
    getConfig().write();
}

void TestComms::testLinesStayOneBlock()
{
    CommMessage message;
    message.channel = "tells";
    message.text = QString::fromUtf8("\x1b[2Ka\xe2\x80\xa9"
                                     "b\xe2\x80\xa8"
                                     "c\x1b[K\bd\x0c\x1b[32me\r\nf");
    message.words = message.text;
    QCOMPARE(CommLogFormat::formatMessage(message, {}), QString("a b cd\x1b[32me  f\x1b[0m"));

    // the channel's colour starts again after a reset however it is written, not after
    // other codes
    message.text = "\x1b[0;0ma\x1b[mb\x1b[31mc\x1b[0;33md";
    message.words = message.text;
    QCOMPARE(CommLogFormat::formatMessage(message, {}, "\x1b[36m"),
             QString("\x1b[36m\x1b[0;0m\x1b[36ma\x1b[m\x1b[36mb\x1b[31mc\x1b[0;33md\x1b[0m"));
}

void TestComms::testReadableOnGray()
{
    // white can't get lighter, so on light gray it has to get darker
    const QColor gray{0x99, 0x99, 0x99};
    const QColor color = ChannelColors::getReadableColor("[38;2;255;255;255m", gray).value();
    QVERIFY(color.lightnessF() < gray.lightnessF());
}

void TestComms::testPreferencesFollowHeardTalkers()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.rememberChannels({{"test-heard", "narrate", "Tales"}});
    settings.setTalkerTypeHeard("test-heard", "player");

    CommunicationsPanelPage page{nullptr};
    page.slot_loadConfig();
    const int row = static_cast<int>(settings.getKnownChannels().indexOf("test-heard"));
    QVERIFY(!deref(page.getFromButton(row)).isEnabled());

    settings.setTalkerTypeHeard("test-heard", "npc");
    QVERIFY(QTest::qWaitFor([&]() { return deref(page.getFromButton(row)).isEnabled(); }));

    settings.rememberChannels({{"test-heard-later", "tell", "Tells"}});
    QVERIFY(QTest::qWaitFor([&]() {
        return page.getChannelTable().rowCount()
               == static_cast<int>(settings.getKnownChannels().size());
    }));
}

void TestComms::testPreferencesRefreshWaits()
{
    const auto restore = changeSettingsForTest();
    auto &settings = setConfig().communicationsPanel;
    settings.rememberChannels({{"test-wait", "narrate", "Tales"}});

    CommunicationsPanelPage page{nullptr};
    page.slot_loadConfig();
    page.show();
    QTableWidget &table = page.getChannelTable();
    const int rows = table.rowCount();

    // an open menu stays
    QPointer<QMenu> menu = deref(page.getColorButton(0)).findChild<QMenu *>();
    deref(menu).popup(QPoint{});
    settings.rememberChannels({{"test-wait-menu", "tell", "Tells"}});
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    QTest::qWait(50);
    QCOMPARE(table.rowCount(), rows);
    QVERIFY(!menu.isNull() && menu->isVisible());
    menu->hide();
    QVERIFY(QTest::qWaitFor([&]() { return table.rowCount() == rows + 1; }));

    // so does a name being typed
    table.editItem(table.item(0, CommunicationsPanelPage::Channel));
    QPointer<QLineEdit> editor = table.viewport()->findChild<QLineEdit *>();
    QVERIFY(!editor.isNull());
    settings.rememberChannels({{"test-wait-editor", "say", "Says"}});
    QTest::qWait(50);
    QCOMPARE(table.rowCount(), rows + 1);
    QVERIFY(!editor.isNull());
    QTest::keyClick(editor.data(), Qt::Key_Escape);
    QVERIFY(QTest::qWaitFor([&]() { return table.rowCount() == rows + 2; }));
}

void TestComms::testLearnedChannels()
{
    const auto restore = changeSettingsForTest();
    setConfig().read(); // whatever earlier tests saved
    auto &settings = setConfig().communicationsPanel;

    GameObserver observer;
    CommTracker tracker{observer, nullptr};
    int saves = 0;
    CommTabModel tabs{tracker, nullptr, [&saves]() { ++saves; }};
    const auto send = [&observer](const QString &raw) {
        sendGmcp(observer, raw.toUtf8().constData());
    };
    const auto say = [&send](const QString &channel) {
        send(QString(R"(Comm.Channel.Text {"channel":"%1","talker":"Bilbo","text":"hi"})")
                 .arg(channel));
    };

    // only a list that says something new is saved
    const QString list = R"(Comm.Channel.List [{"name":"test-listed","command":"narrate"}])";
    send(list);
    QCOMPARE(saves, 1);
    send(list);
    QCOMPARE(saves, 1);

    // '=' separates the name from the value in the saved settings
    say("test=equals");
    QVERIFY(!settings.getKnownChannels().contains("test=equals"));
    QCOMPARE(saves, 1);

    // silent channels filling every place don't keep one with a message out
    std::vector<Configuration::CommunicationsPanelSettings::ChannelInfo> silent;
    for (int i = 0; i < Configuration::CommunicationsPanelSettings::MAX_CHANNELS; ++i) {
        silent.push_back({QString("test-silent-%1").arg(i), {}, {}});
    }
    std::ignore = settings.rememberChannels(silent);
    say("test-late");
    QVERIFY(tabs.findChannel("test-late") > 0);
    QCOMPARE(settings.getKnownChannels().size(),
             Configuration::CommunicationsPanelSettings::MAX_CHANNELS);

    // once every place has had messages, others are not saved again and again
    for (const QString &channel : QStringList{settings.getKnownChannels()}) {
        say(channel);
    }
    const int full = saves;
    say("test-no-room");
    say("test-no-room");
    QCOMPARE(saves, full);
}

QTEST_MAIN(TestComms)
