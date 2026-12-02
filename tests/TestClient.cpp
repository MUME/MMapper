// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestClient.h"

#include "../src/client/InputHistory.h"
#include "../src/configuration/configuration.h"
#include "../src/global/AnsiHtml.h"
#include "../src/global/AnsiTextUtils.h"
#include "../src/mpi/MumeEditOptions.h"
#include "../src/mpi/MumeEditOptionsJson.h"
#include "../src/mpi/RemoteEditDocumentOps.h"
#include "../src/proxy/GmcpMessage.h"

#include <optional>
#include <tuple>
#include <utility>
#include <vector>

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QtTest/QtTest>

TestClient::TestClient()
{
    setEnteredMain();
}

TestClient::~TestClient() = default;

namespace { // anonymous

// Local replicas of InputWidget::forwardHistory()/backwardHistory() (see
// inputwidget.cpp), operating directly on an InputHistory instance instead
// of a QPlainTextEdit, so the iterator dance (including its boundary
// asymmetry) can be pinned without constructing a QWidget.
struct NODISCARD HistoryNav final
{
    InputHistory &history;
    QString text;
    bool boundaryHit = false;
    QString boundaryMessage;

    explicit HistoryNav(InputHistory &history_)
        : history(history_)
    {}

    // Mirrors InputWidget::backwardHistory() (Up key).
    void up()
    {
        boundaryHit = false;
        if (history.atEnd()) {
            boundaryHit = true;
            boundaryMessage = "Reached end of input history";
            return;
        }
        text = history.value();
        if (!history.atEnd()) {
            history.forward();
        }
    }

    // Mirrors InputWidget::forwardHistory() (Down key).
    void down()
    {
        boundaryHit = false;
        text.clear();
        if (history.atFront()) {
            boundaryHit = true;
            boundaryMessage = "Reached beginning of input history";
            return;
        }
        if (history.atEnd()) {
            history.backward();
        }
        if (!history.atFront()) {
            history.backward();
            text = history.value();
        }
    }
};

} // namespace

void TestClient::inputHistoryDedupVsBackOnly()
{
    // InputHistory::addInputLine() only dedups against back() (the OLDEST
    // entry, since push_front() is used to add the newest), not against the
    // most-recently-added entry. This is a deliberate pin of that quirk.
    InputHistory history;
    history.addInputLine("a");
    history.addInputLine("a"); // back() == "a" -> not added again
    HistoryNav nav(history);
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("a"));
    nav.up();
    QVERIFY(nav.boundaryHit); // only one entry total

    InputHistory history2;
    history2.addInputLine("a");
    history2.addInputLine("b");
    // Exercises adding "a" again: back() ("a", the oldest entry) equals the
    // new string, so it does NOT get re-added.
    history2.addInputLine("a");
    HistoryNav nav2(history2);
    nav2.up();
    QCOMPARE(nav2.text, QStringLiteral("b"));
    nav2.up();
    QCOMPARE(nav2.text, QStringLiteral("a"));
    nav2.up();
    QVERIFY(nav2.boundaryHit); // only two entries total: [b, a]
}

void TestClient::inputHistoryEmptyLineSkipped()
{
    InputHistory history;
    history.addInputLine(QString());
    HistoryNav nav(history);
    nav.up();
    QVERIFY(nav.boundaryHit);
}

void TestClient::inputHistoryCap()
{
    const int savedLimit = getConfig().integratedClient.linesOfInputHistory;
    setConfig().integratedClient.linesOfInputHistory = 2;

    InputHistory history;
    history.addInputLine("one");
    history.addInputLine("two");
    history.addInputLine("three");

    HistoryNav nav(history);
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("three"));
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("two"));
    nav.up();
    QVERIFY(nav.boundaryHit); // "one" was trimmed by the cap

    setConfig().integratedClient.linesOfInputHistory = savedLimit;
}

void TestClient::inputHistoryNavigation()
{
    const int savedLimit = getConfig().integratedClient.linesOfInputHistory;
    setConfig().integratedClient.linesOfInputHistory = 100;

    InputHistory history;
    history.addInputLine("cmd1");
    history.addInputLine("cmd2");
    history.addInputLine("cmd3");

    HistoryNav nav(history);
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("cmd3"));
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("cmd2"));
    nav.up();
    QCOMPARE(nav.text, QStringLiteral("cmd1"));
    nav.up();
    QVERIFY(nav.boundaryHit);
    QCOMPARE(nav.boundaryMessage, QStringLiteral("Reached end of input history"));
    // Text is left untouched (still the last retrieved value) on this boundary.
    QCOMPARE(nav.text, QStringLiteral("cmd1"));

    // Pin the down-navigation asymmetry: the first Down after running off
    // the end skips over "cmd1" (the value last shown by up()) and lands on
    // "cmd2" instead.
    nav.down();
    QVERIFY(!nav.boundaryHit);
    QCOMPARE(nav.text, QStringLiteral("cmd2"));
    nav.down();
    QCOMPARE(nav.text, QStringLiteral("cmd3"));
    nav.down();
    QVERIFY(nav.boundaryHit);
    QCOMPARE(nav.boundaryMessage, QStringLiteral("Reached beginning of input history"));
    // Text is cleared on this boundary.
    QCOMPARE(nav.text, QString());

    setConfig().integratedClient.linesOfInputHistory = savedLimit;
}

void TestClient::tabHistoryWordExtraction()
{
    const int savedCap = getConfig().integratedClient.tabCompletionDictionarySize;
    setConfig().integratedClient.tabCompletionDictionarySize = 100;

    TabHistory history;
    // MIN_WORD_LENGTH is 3, and the extraction requires length > 3, so only
    // words of 4+ characters are kept ("cat" and "at" are dropped, "look"
    // and "kill" are kept). Newest word is pushed to the front, so the
    // dictionary order is [kill, look].
    history.addInputLine("look at cat and kill");

    // "kill" is returned normally; "look" is the last (oldest) dictionary
    // entry, so finding it reverts to nullopt per nextMatch()'s wraparound
    // contract (see InputHistory.h), and the iterator resets.
    QCOMPARE(history.nextMatch(""), std::make_optional(QStringLiteral("kill")));
    QCOMPARE(history.nextMatch(""), std::optional<QString>{});
    QCOMPARE(history.nextMatch(""), std::make_optional(QStringLiteral("kill")));

    setConfig().integratedClient.tabCompletionDictionarySize = savedCap;
}

void TestClient::tabHistoryCap()
{
    const int savedCap = getConfig().integratedClient.tabCompletionDictionarySize;
    setConfig().integratedClient.tabCompletionDictionarySize = 2;

    TabHistory history;
    history.addInputLine("alpha");
    history.addInputLine("bravo");
    history.addInputLine("gamma");

    // Only the two most-recently-added words survive the cap: [gamma, bravo].
    // "bravo" is the last (oldest) entry, so per nextMatch()'s wraparound
    // contract it reverts to nullopt instead of being returned directly.
    QCOMPARE(history.nextMatch(""), std::make_optional(QStringLiteral("gamma")));
    QCOMPARE(history.nextMatch(""), std::optional<QString>{});

    setConfig().integratedClient.tabCompletionDictionarySize = savedCap;
}

void TestClient::tabHistoryNextMatchCycling()
{
    const int savedCap = getConfig().integratedClient.tabCompletionDictionarySize;
    setConfig().integratedClient.tabCompletionDictionarySize = 100;

    TabHistory history;
    history.addInputLine("apple avocado banana apricot");
    // Dictionary (newest first): apricot, banana, avocado, apple. Only
    // "apricot" and "apple" start with "ap" ("avocado" starts with "av").

    QCOMPARE(history.nextMatch("ap"), std::make_optional(QStringLiteral("apricot")));
    // "apple" is the next match, but it is also the last overall dictionary
    // entry: per TabHistory::nextMatch()'s documented wraparound contract,
    // finding a match on the final entry reverts to nullopt (mirroring
    // InputWidget::tabComplete()'s apply-then-immediately-revert quirk for
    // that case) and resets the iterator, skipping over "banana" and
    // "avocado" along the way without returning them (they don't match).
    QCOMPARE(history.nextMatch("ap"), std::optional<QString>{});
    // The iterator was reset, so the cycle restarts from the newest entry.
    QCOMPARE(history.nextMatch("ap"), std::make_optional(QStringLiteral("apricot")));

    // No match at all also yields nullopt and resets.
    QCOMPARE(history.nextMatch("zzz"), std::optional<QString>{});
    QCOMPARE(history.nextMatch("ap"), std::make_optional(QStringLiteral("apricot")));

    setConfig().integratedClient.tabCompletionDictionarySize = savedCap;
}

// --- RemoteEditDocumentOps ---
// Widget-free core of the MPI remote editor's text operations; exercised directly
// against a QTextDocument (no RemoteEditWidget/QPlainTextEdit involved).

void TestClient::remoteEditJustifyTextRewrapsLongLines()
{
    const QString input = QStringLiteral("one two three four five six seven eight nine ten\n");
    const QString result = mmqt::remoteEditJustifyText(input, 20);

    const QStringList lines = result.split(QChar('\n'), Qt::SkipEmptyParts);
    QVERIFY(lines.size() > 1);
    for (const QString &line : lines) {
        QVERIFY2(line.length() <= 20, qPrintable(line));
    }
    // All the original words must still be present, just rewrapped.
    for (const char *word :
         {"one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"}) {
        QVERIFY(result.contains(QString::fromLatin1(word)));
    }
}

void TestClient::remoteEditExpandTabsExpandsSelection()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("a\tb"));

    QTextCursor cur(&doc);
    cur.select(QTextCursor::Document);
    mmqt::remoteEditExpandTabs(cur);

    const QString text = doc.toPlainText();
    QVERIFY(!text.contains(QChar('\t')));
    // Tab stops are every 8 columns, so "a" (1 col) + tab expands to 7 spaces.
    QCOMPARE(text, QStringLiteral("a") + QString(7, QChar(' ')) + QStringLiteral("b"));
}

void TestClient::remoteEditRemoveDuplicateSpacesCollapses()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("a    b   c"));

    QTextCursor cur(&doc);
    cur.select(QTextCursor::Document);
    mmqt::remoteEditRemoveDuplicateSpaces(cur);

    QCOMPARE(doc.toPlainText(), QStringLiteral("a b c"));
}

void TestClient::remoteEditJoinLinesCombinesBlocks()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("line one\nline two"));

    // Only the first (and only non-final) block is selected; joinLines' "join the next
    // line if only one line is selected" feature should pull in the final block too.
    QTextCursor cur(&doc);
    cur.movePosition(QTextCursor::Start);
    cur.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    mmqt::remoteEditJoinLines(cur);

    QCOMPARE(doc.toPlainText(), QStringLiteral("line one line two"));
}

void TestClient::remoteEditPrefixPartialSelectionQuotesLines()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("abc\ndef"));

    QTextCursor cur(&doc);
    cur.select(QTextCursor::Document);
    mmqt::remoteEditPrefixPartialSelection(cur, QStringLiteral("> "));

    QCOMPARE(doc.toPlainText(), QStringLiteral("> abc\n> def"));
}

void TestClient::remoteEditFindWrapsAround()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("foo bar foo"));

    // Position the cursor after the last "foo", so a forward search must wrap around
    // to find the first occurrence.
    QTextCursor cur(&doc);
    cur.movePosition(QTextCursor::End);

    const auto outcome = mmqt::remoteEditFind(doc, cur, QStringLiteral("foo"), {});
    QCOMPARE(outcome.result, mmqt::RemoteEditFindResultEnum::FOUND_AFTER_WRAP);
    QCOMPARE(outcome.cursor.selectedText(), QStringLiteral("foo"));
    QCOMPARE(outcome.cursor.selectionStart(), 0);

    // Searching for something absent must report NOT_FOUND and leave the returned
    // cursor equal to the one that was passed in.
    const auto missing = mmqt::remoteEditFind(doc, cur, QStringLiteral("nope"), {});
    QCOMPARE(missing.result, mmqt::RemoteEditFindResultEnum::NOT_FOUND);
}

void TestClient::remoteEditReplaceAllReplacesEveryOccurrence()
{
    QTextDocument doc;
    doc.setPlainText(QStringLiteral("foo bar foo baz foo"));

    const int replacements = mmqt::remoteEditReplaceAll(doc,
                                                        QStringLiteral("foo"),
                                                        QStringLiteral("qux"),
                                                        {});
    QCOMPARE(replacements, 3);
    QCOMPARE(doc.toPlainText(), QStringLiteral("qux bar qux baz qux"));
}

void TestClient::remoteEditStatusReportsTabsLongLinesAndTrailingSpace()
{
    QTextDocument doc;
    const QString longLine(85, QChar('x'));
    doc.setPlainText(QStringLiteral("a\tb\n") + longLine + QStringLiteral("\ntrailing   \n"));

    QTextCursor cur(&doc);
    cur.movePosition(QTextCursor::Start);
    const auto info = mmqt::computeRemoteEditStatus(cur);

    QCOMPARE(info.line, 1);
    QCOMPARE(info.col, 1);
    QVERIFY(!info.selection);
    QVERIFY(info.hasTabs);
    QVERIFY(info.hasLongLines);
    QVERIFY(info.hasTrailingSpace);
}

void TestClient::defaultCharacterEncodingIsUtf8()
{
    QCOMPARE(getConfig().general.characterEncoding, CharacterEncodingEnum::UTF8);
}

namespace {
NODISCARD MumeEditOptions parseOptions(const char *json)
{
    const GmcpMessage msg{GmcpMessageTypeEnum::MUME_CLIENT_EDIT, GmcpJson{QString::fromUtf8(json)}};
    return parseMumeEditOptions(msg.getJsonDocument()->getObject().value());
}
} // namespace

void TestClient::parseMumeEditOptionsFromGmcp()
{
    // No keys: everything is allowed and size is unlimited.
    const auto none = parseOptions(R"({"id":1})");
    QVERIFY(!none.allowed.has_value());
    QVERIFY(!none.maxSize.has_value());
    QVERIFY(none.isCodepointAllowed(0x1F600));

    // A present "allowed-ranges" key always restricts, even when empty.
    const auto empty = parseOptions(R"({"id":1,"allowed-ranges":[]})");
    QVERIFY(empty.allowed.has_value());
    QVERIFY(!empty.isCodepointAllowed(U'A'));

    const auto latin1 = parseOptions(
        R"({"id":1,"max-size":100,"allowed-ranges":[[0,255],"ansi-sgr"]})");
    QCOMPARE(latin1.maxSize.value(), 100);
    QVERIFY(latin1.isCodepointAllowed(0xE9));
    QVERIFY(!latin1.isCodepointAllowed(0x20AC));
    QVERIFY(latin1.allowed->ansiSgr);

    // Malformed entries and non-positive sizes are ignored.
    const auto bad = parseOptions(
        R"({"id":1,"max-size":0,"allowed-ranges":[[5],"bogus",[10,"x"]]})");
    QVERIFY(!bad.maxSize.has_value());
    QVERIFY(bad.allowed.has_value());

    // The legacy underscore spelling is still accepted.
    QCOMPARE(parseOptions(R"({"max_size":7})").maxSize.value(), 7);
}

void TestClient::decodeUtf8OrLatin1Test()
{
    QCOMPARE(mmqt::decodeUtf8OrLatin1("caf\xc3\xa9"), QString::fromUtf8("caf\xc3\xa9"));
    QCOMPARE(mmqt::decodeUtf8OrLatin1("caf\xe9"), QString::fromUtf8("caf\xc3\xa9"));
    QCOMPARE(mmqt::decodeUtf8OrLatin1("\xef\xbb\xbf"
                                      "hi"),
             QString("hi"));
}

void TestClient::mumeEditOptionsAllowedRangesValidation()
{
    MumeEditOptions opts;
    // Unrestricted by default
    QVERIFY(opts.isCodepointAllowed(U'A'));
    QVERIFY(opts.isCodepointAllowed(U'é'));
    QVERIFY(opts.isCodepointAllowed(U'界'));
    QVERIFY(opts.isCodepointAllowed(0x1F600)); // emoji

    // Restricted ranges
    opts.allowed.emplace();
    opts.allowed->ranges.push_back({32, 126}); // ASCII printable

    QVERIFY(opts.isCodepointAllowed(U'A'));
    QVERIFY(opts.isCodepointAllowed(U' '));
    QVERIFY(!opts.isCodepointAllowed(U'é')); // 0xE9 = 233
    QVERIFY(!opts.isCodepointAllowed(0x1F600));

    // The "emoji" token is parsed but never widens what is accepted: MUME rewrites emoji
    // modifiers (U+FE0F, U+200D, U+20E3) and emoji outside its numeric ranges to '?'.
    opts.allowed->emoji = true;
    QVERIFY(!opts.isCodepointAllowed(0x200D));
    QVERIFY(!opts.isCodepointAllowed(0xFE0F));
    QVERIFY(!opts.isCodepointAllowed(0x20E3));
    QVERIFY(!opts.isCodepointAllowed(0x1F600));
    QVERIFY(!opts.isCodepointAllowed(U'é'));
    QVERIFY(MumeEditOptions::isInvisibleEmojiModifier(0xFE0F));
    QVERIFY(MumeEditOptions::isInvisibleEmojiModifier(0xE0067));
    QVERIFY(!MumeEditOptions::isInvisibleEmojiModifier(0x1F329));

    // Multiple ranges
    opts.allowed->ranges.push_back({160, 255}); // Latin-1 supplement
    QVERIFY(opts.isCodepointAllowed(U'é'));

    // Ranges as advertised by MUME in MUME.Client.Edit (subset): the lightning cloud
    // U+1F329 is inside [127744,128511], so the editor must not flag it.
    MumeEditOptions mume;
    mume.allowed.emplace();
    mume.allowed->ansiSgr = true;
    mume.allowed->ranges = {{9, 13}, {32, 126}, {160, 172}, {174, 591}, {127744, 128511}};
    // emoji token off: the numeric range alone must allow it.
    QVERIFY(mume.isCodepointAllowed(0x1F329));
    QVERIFY(!mume.isCodepointAllowed(0x1F600)); // outside the numeric ranges
    QVERIFY(mume.isCodepointAllowed(U'A'));
    QVERIFY(!mume.isCodepointAllowed(U'界'));

    // Malformed ranges from the server are ignored, never widened.
    MumeEditOptions bad;
    bad.allowed.emplace(); // the server sent the key, so it restricts even if nothing is usable
    bad.allowed->tryAddRange(32, -1);
    bad.allowed->tryAddRange(-5, 10);
    bad.allowed->tryAddRange(5, 3);
    bad.allowed->tryAddRange(0, 0x110000);
    QVERIFY(bad.allowed->ranges.empty());
    // If every range is malformed, everything is flagged (warn rather than silently accept).
    QVERIFY(!bad.isCodepointAllowed(U'A'));
    bad.allowed->tryAddRange(9, 13);
    QCOMPARE(bad.allowed->ranges.size(), size_t{1});
    QVERIFY(bad.isCodepointAllowed(U'\n'));

    // Non-positive size limits mean "no limit".
    MumeEditOptions size;
    size.trySetMaxSize(-1);
    QVERIFY(!size.maxSize.has_value());
    size.trySetMaxSize(0);
    QVERIFY(!size.maxSize.has_value());
    size.trySetMaxSize(204799);
    QCOMPARE(size.maxSize.value(), 204799);

    // Text-level checks shared by the internal and external editors (surrogate pairs included).
    QVERIFY(!mume.hasDisallowedCodepoints(QString::fromUtf8("Orlanth \xF0\x9F\x8C\xA9")));
    QVERIFY(mume.hasDisallowedCodepoints(QString::fromUtf8("\xE7\x95\x8C")));
    MumeEditOptions limit;
    limit.maxSize = 4;
    QVERIFY(!limit.exceedsMaxSize(QString::fromUtf8("\xF0\x9F\x8C\xA9"))); // 4 UTF-8 bytes
    QVERIFY(limit.describeIssues(QString::fromUtf8("\xF0\x9F\x8C\xA9")).isEmpty());
    QVERIFY(!mume.describeIssues(QString::fromUtf8("\xE7\x95\x8C")).isEmpty());
    // The message names invisible offenders, once each.
    const QString keycap = mume.describeIssues(
        QString::fromUtf8("1\xEF\xB8\x8F\xE2\x83\xA3 1\xEF\xB8\x8F"));
    QVERIFY(keycap.contains(QStringLiteral("U+FE0F")));
    QVERIFY(keycap.contains(QStringLiteral("U+20E3")));
    QCOMPARE(keycap.count(QStringLiteral("U+FE0F")), 1);
    {
        // An empty restriction (e.g. only the "emoji" token) still restricts plain text.
        MumeEditOptions restricted;
        restricted.allowed.emplace();
        restricted.allowed->emoji = true;
        QVERIFY(!restricted.isCodepointAllowed(U'A'));
        QVERIFY(!restricted.isCodepointAllowed(0x1F600));
    }
    limit.maxSize = 3;
    QVERIFY(limit.exceedsMaxSize(QString::fromUtf8("\xF0\x9F\x8C\xA9")));
    QVERIFY(!MumeEditOptions{}.exceedsMaxSize(QString(100000, QChar(u'x'))));
}

void TestClient::linkifiedUrlKeepsSurroundingFont()
{
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();
    QFont font{"Menlo"};
    font.setPointSize(14);
    conv.format.setFont(font);
    conv.cursor.setCharFormat(conv.format);

    const QString url = "https://mume.org/about/history";
    conv.displayText(QString("see %1 now").arg(url));

    std::optional<QTextCharFormat> linkFormat;
    std::optional<QTextCharFormat> afterFormat;
    for (auto it = doc.begin().begin(); !it.atEnd(); ++it) {
        const QTextFragment frag = it.fragment();
        if (frag.text() == url) {
            linkFormat = frag.charFormat();
        } else if (linkFormat && !afterFormat) {
            afterFormat = frag.charFormat();
        }
    }

    QVERIFY(linkFormat.has_value());
    QVERIFY(linkFormat->isAnchor());
    QCOMPARE(linkFormat->anchorHref(), url);
    QCOMPARE(linkFormat->toolTip(), url);
    QCOMPARE(linkFormat->font().family(), font.family());
    QCOMPARE(linkFormat->font().pointSize(), font.pointSize());

    QVERIFY(afterFormat.has_value());
    QVERIFY(!afterFormat->isAnchor());
    QCOMPARE(afterFormat->font().family(), font.family());
}

void TestClient::osc8Hyperlinks()
{
    // Renders the input and returns each fragment's text with its link target ("" if none).
    const auto render = [](const QString &input) {
        QTextDocument doc;
        mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
        conv.init();
        conv.displayText(input);
        std::vector<std::pair<QString, QString>> result;
        for (auto it = doc.begin().begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            const QTextCharFormat fmt = frag.charFormat();
            result.emplace_back(frag.text(), fmt.isAnchor() ? fmt.anchorHref() : QString{});
        }
        return result;
    };
    using Fragments = std::vector<std::pair<QString, QString>>;

    // ST-terminated https link, followed by plain text
    QCOMPARE(render("a \x1B]8;;https://mume.org/\x1B\\MUME\x1B]8;;\x1B\\ b"),
             (Fragments{{"a ", ""}, {"MUME", "https://mume.org/"}, {" b", ""}}));

    // BEL-terminated mailto link, with an id parameter
    QCOMPARE(render("\x1B]8;id=1;mailto:admin@mume.org\aMail\x1B]8;;\a"),
             (Fragments{{"Mail", "mailto:admin@mume.org"}}));

    // disallowed scheme: shown as plain text
    QCOMPARE(render("\x1B]8;;javascript:alert(1)\x1B\\click\x1B]8;;\x1B\\"),
             (Fragments{{"click", ""}}));

    // non-ASCII URL (here: a C1 control): shown as plain text
    QCOMPARE(render(QString::fromUtf16(u"\x1B]8;;https://mume.org/a\u009Bb\x1B\\x\x1B]8;;\x1B\\")),
             (Fragments{{"x", ""}}));

    // other OSC sequences (here: window title) are dropped
    QCOMPARE(render("x\x1B]0;title\ay"), (Fragments{{"xy", ""}}));

    // the link opens the encoded URL, but its tooltip shows the readable form
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();
    conv.displayText(u"\x1B]8;;https://mume.org/caf%C3%A9\x1B\\cafe\x1B]8;;\x1B\\");
    const QTextCharFormat fmt = doc.begin().begin().fragment().charFormat();
    QCOMPARE(fmt.anchorHref(), QString("https://mume.org/caf%C3%A9"));
    QCOMPARE(fmt.toolTip(), QString::fromUtf8("https://mume.org/café"));
}

void TestClient::spinnerBackspaces()
{
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();

    // a spinning prompt: each frame stays visible, with nothing after it, until the next
    conv.displayText(u"> |\b");
    QCOMPARE(doc.toPlainText(), QString("> |"));
    conv.displayText(u"/\b");
    QCOMPARE(doc.toPlainText(), QString("> /"));
    conv.displayText(u"-\b\\");
    QCOMPARE(doc.toPlainText(), QString("> \\"));

    // a backspace doesn't reach into the previous line
    conv.displayText(u"\n\b\bx");
    QCOMPARE(doc.toPlainText(), QString("> \\\nx"));
}

void TestClient::carriageReturnRedrawsPrompt()
{
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();

    conv.displayText(u"line\r\n");
    // a prompt that ends with CR (telnet's CR NUL) is overwritten by the next one
    conv.displayText(QStringView{u"o HP:Fine>\r\0", 12});
    QCOMPARE(doc.toPlainText(), QString("line\no HP:Fine>"));
    conv.displayText(u"o HP:Hurt>");
    QCOMPARE(doc.toPlainText(), QString("line\no HP:Hurt>"));

    // a prompt that starts with CR overwrites the previous one, also after a colour change
    conv.displayText(u"\r\x1B[32m* HP:Fine>");
    QCOMPARE(doc.toPlainText(), QString("line\n* HP:Fine>"));

    // CR then erase-line clears the line right away
    conv.displayText(u"\r\x1B[K");
    QCOMPARE(doc.toPlainText(), QString("line\n"));

    // CR LF is still a line break, even when split across chunks
    conv.displayText(u"a\r");
    conv.displayText(u"\nb");
    QCOMPARE(doc.toPlainText(), QString("line\na\nb"));

    // text after a prompt that erases the rest of its line, then redraws it, goes on it,
    // as MUME sends it (with telnet's CR NUL)
    conv.displayText(u"\r\npro> ");
    conv.displayText(QStringView{u"\x1B[K\r\0\x1B[KDone.\r\n", 15});
    QCOMPARE(doc.toPlainText(), QString("line\na\nb\nDone.\n"));
}

void TestClient::rightToLeftTextStaysLeftToRight()
{
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();

    // A row of MUME's unicode table: the first character with a direction is U+0608, which is
    // Arabic; the LRM after it keeps the cells in order but comes too late to set the direction.
    conv.displayText(
        u"\x1B[1m060_\x1B[0m \u2502 \u2B1A \u2502 \u0606 \u2502 \u0607 \u2502 \u0608\u200E \u2502 "
        u"\u0609 \u2502 \u060A \u2502 \u060B\u200E\n");
    doc.setTextWidth(2000);
    std::ignore = doc.size(); // lays out the document
    const QTextLayout &layout = deref(doc.begin().layout());
    QVERIFY(layout.lineCount() > 0);
    // the line starts at the left edge, not right-aligned
    QVERIFY(layout.lineAt(0).cursorToX(0) < 100.0);
}

void TestClient::manyColourRunsAreOneEdit()
{
    QTextDocument doc;
    mmqt::AnsiTextToDocument conv{doc, mmqt::AnsiHtmlDefaults{}};
    conv.init();

    // A line with a colour change every few characters, like MUME's 24-bit colour test.
    QString line;
    for (int i = 0; i < 100; ++i) {
        line += QString("\x1B[48;2;%1;0;0m#%2").arg(i).arg(i, 3, 10, QChar('0'));
    }
    line += "\x1B[0m\n";

    // Each change to a laid out document lays it out again, so the runs must be one change.
    std::ignore = doc.documentLayout(); // contentsChange is only emitted with a layout
    QSignalSpy spy{&doc, &QTextDocument::contentsChange};
    conv.displayText(line);
    QCOMPARE(spy.count(), 1);
    QCOMPARE(doc.begin().text().size(), qsizetype{400});
}

void TestClient::incompleteAnsiSuffix()
{
    using mmqt::findIncompleteAnsiSuffix;

    // complete text
    QCOMPARE(findIncompleteAnsiSuffix(u"plain"), qsizetype{-1});
    QCOMPARE(findIncompleteAnsiSuffix(u"a\x1B[31mb"), qsizetype{-1});
    QCOMPARE(findIncompleteAnsiSuffix(u"a\x1B]8;;http://x\x1B\\b"), qsizetype{-1});
    QCOMPARE(findIncompleteAnsiSuffix(u"a\x1B]8;;http://x\ab"), qsizetype{-1});
    QCOMPARE(findIncompleteAnsiSuffix(u"a\x1B(B"), qsizetype{-1});

    // a chunk that ends in the middle of a sequence
    QCOMPARE(findIncompleteAnsiSuffix(u"#5b9b\x1B"), qsizetype{5});
    QCOMPARE(findIncompleteAnsiSuffix(u"ab\x1B[48;2;184"), qsizetype{2});
    QCOMPARE(findIncompleteAnsiSuffix(u"ab\x1B]8;;http://ex"), qsizetype{2});
    // the ESC of the ST that ends an OSC
    QCOMPARE(findIncompleteAnsiSuffix(u"ab\x1B]8;;http://x\x1B"), qsizetype{2});
    // a later sequence after a finished one
    QCOMPARE(findIncompleteAnsiSuffix(u"\x1B[1mab\x1B["), qsizetype{6});

    // a stray ESC [ with nothing after it for too long isn't held back forever
    QCOMPARE(findIncompleteAnsiSuffix(QString::fromUtf16(u"\x1B[") + QString(100, QChar(u'1'))),
             qsizetype{-1});
}

QTEST_MAIN(TestClient)

#include "TestClient.moc"
