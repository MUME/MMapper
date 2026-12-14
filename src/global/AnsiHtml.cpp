// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "AnsiHtml.h"

#include "Consts.h"
#include "TextUtils.h"
#include "utils.h"

#include <algorithm>
#include <cassert>
#include <functional>
#include <utility>

#include <QFont>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextOption>
#include <QUrl>

namespace { // anonymous

void foreach_char(const QChar qchar,
                  const QStringView text,
                  const std::function<void()> &callback_qchar,
                  const std::function<void(const QStringView nonQchar)> &callback_between)
{
    qsizetype pos = 0;
    const qsizetype end = text.length();
    while (pos != end) {
        const qsizetype qcharIndex = text.indexOf(qchar, pos);
        if (qcharIndex < 0) {
            callback_between(text.mid(pos));
            break;
        }

        callback_between(text.mid(pos, qcharIndex - pos));
        callback_qchar();
        pos = qcharIndex + 1;
    }
}

void foreach_backspace(const QStringView text,
                       const std::function<void()> &callback_backspace,
                       const std::function<void(const QStringView nonBackspace)> &callback_between)
{
    foreach_char(char_consts::C_BACKSPACE, text, callback_backspace, callback_between);
}

// OSC 8 hyperlink: ESC ] 8 ; params ; URI ST, where ST is ESC \ or BEL. Returns the URI, which
// is empty for the sequence that closes the link, or nullopt if this isn't a valid OSC 8.
NODISCARD std::optional<QStringView> parseOsc8Uri(QStringView seq)
{
    if (!seq.startsWith(u"\x1B]8;")) {
        return std::nullopt;
    }
    seq = seq.mid(4);
    if (seq.endsWith(u'\a')) {
        seq.chop(1);
    } else if (seq.endsWith(u"\x1B\\")) {
        seq.chop(2);
    } else {
        return std::nullopt;
    }
    const auto semicolon = seq.indexOf(u';');
    if (semicolon < 0) {
        return std::nullopt;
    }
    return seq.mid(semicolon + 1);
}

// Only well-formed http, https and mailto URLs become clickable.
NODISCARD std::optional<QString> toLinkHref(const QStringView uri)
{
    // URLs are printable ASCII (RFC 3986); anything else is shown as plain text.
    if (!std::all_of(uri.begin(), uri.end(), [](const QChar qc) {
            return qc.unicode() > 0x20 && qc.unicode() < 0x7F;
        })) {
        return std::nullopt;
    }
    const QUrl url{uri.toString(), QUrl::StrictMode};
    if (!url.isValid()) {
        return std::nullopt;
    }
    const QString scheme = url.scheme().toLower();
    const bool isWeb = (scheme == "http" || scheme == "https") && !url.host().isEmpty();
    const bool isMail = scheme == "mailto" && !url.path().isEmpty();
    if (!isWeb && !isMail) {
        return std::nullopt;
    }
    return QString::fromUtf8(url.toEncoded());
}

} // namespace

namespace mmqt {

// Every escape sequence the renderer acts on: OSC sequences first, then the others.
NODISCARD static const QRegularExpression &getEscapeRegex()
{
    static const QRegularExpression regex{
        R"regex(\x1B\][^\x07\x1B]*(?:\x07|\x1B\\)|\x1B[^A-Za-z\x1B]*[A-Za-z]?)regex"};
    return regex;
}

void setAnsiDefaultFormat(QTextCharFormat &format, const AnsiHtmlDefaults &defaults)
{
    format.setBackground(defaults.defaultBg);
    format.setForeground(defaults.defaultFg);
    format.setFontWeight(QFont::Normal);
    format.setFontUnderline(false);
    format.setFontItalic(false);
    format.setFontStrikeOut(false);
}

RawAnsi updateAnsiFormat(QTextCharFormat &format,
                         const AnsiHtmlDefaults &defaults,
                         const RawAnsi &before,
                         RawAnsi updated)
{
    if (before == updated) {
        return updated;
    }

    if (updated == RawAnsi{}) {
        setAnsiDefaultFormat(format, defaults);
        return updated;
    }

    const auto diff = before.getFlags() ^ updated.getFlags();

    for (const AnsiStyleFlagEnum flag : diff) {
        switch (flag) {
        case AnsiStyleFlagEnum::Italic:
            format.setFontItalic(updated.hasItalic());
            break;
        case AnsiStyleFlagEnum::Underline: {
            // QTextCharFormat doesn't support other underline styles.
            format.setFontUnderline(updated.hasUnderline());
            using ULS = QTextCharFormat::UnderlineStyle;
            const auto style = std::invoke([&updated]() -> QTextCharFormat::UnderlineStyle {
                switch (updated.getUnderlineStyle()) {
                case AnsiUnderlineStyleEnum::Dotted:
                    return ULS::DotLine;
                case AnsiUnderlineStyleEnum::Curly:
                    return ULS::WaveUnderline;
                case AnsiUnderlineStyleEnum::Dashed:
                    return ULS::DashUnderline;
                case AnsiUnderlineStyleEnum::None:
                case AnsiUnderlineStyleEnum::Normal:
                case AnsiUnderlineStyleEnum::Double: // not supported by Qt
                default:
                    return ULS::SingleUnderline;
                }
            });
            format.setUnderlineStyle(style);
            break;
        }
        case AnsiStyleFlagEnum::Strikeout:
            format.setFontStrikeOut(updated.hasStrikeout());
            break;
        case AnsiStyleFlagEnum::Bold:
        case AnsiStyleFlagEnum::Faint:
            if (updated.hasBold()) {
                format.setFontWeight(QFont::Bold);
            } else if (updated.hasFaint()) {
                format.setFontWeight(QFont::Light);
            } else {
                format.setFontWeight(QFont::Normal);
            }
            break;
        case AnsiStyleFlagEnum::Blink:   // ignored
        case AnsiStyleFlagEnum::Reverse: // handled below
        case AnsiStyleFlagEnum::Conceal: // handled below
            break;
        }
    }

    const bool conceal = updated.hasConceal();
    const bool reverse = updated.hasReverse();
    const bool intense = updated.hasBold();

    auto bg = mmqt::decodeColor(updated.bg, defaults.defaultBg, false);
    auto fg = mmqt::decodeColor(updated.fg, defaults.defaultFg, intense);
    auto ul = mmqt::decodeColor(updated.ul, defaults.getDefaultUl(), intense);

    if (reverse) {
        // was swap(fg, bg) before we supported underline color
        mmqt::reverseInPlace(fg);
        mmqt::reverseInPlace(bg);
        mmqt::reverseInPlace(ul);
    }

    // Create a config setting and use it here if you really want to miss text that others will see!
    bool userExplicitlyOptedInForConceal = false;
    if (conceal && userExplicitlyOptedInForConceal) {
        ul = fg = bg;
    }

    format.setBackground(bg);
    format.setForeground(fg);
    format.setUnderlineColor(ul);
    return updated;
}

AnsiTextToDocument::AnsiTextToDocument(QTextDocument &document,
                                       AnsiHtmlDefaults def,
                                       const bool input_linkify)
    : cursor{document.rootFrame()->firstCursorPosition()}
    , format{cursor.charFormat()}
    , defaults{std::move(def)}
    , linkify{input_linkify}
{}

void AnsiTextToDocument::init()
{
    QTextDocument &document = deref(cursor.document());
    QTextFrameFormat frameFormat = document.rootFrame()->frameFormat();
    frameFormat.setBackground(defaults.defaultBg);
    frameFormat.setForeground(defaults.defaultFg);
    document.rootFrame()->setFrameFormat(frameFormat);

    // Like a terminal, lay out every line left to right; otherwise Qt makes a line that starts
    // with Arabic or Hebrew (after only digits, punctuation or symbols) right-to-left.
    QTextOption option = document.defaultTextOption();
    option.setTextDirection(Qt::LeftToRight);
    document.setDefaultTextOption(option);

    format = cursor.charFormat();
    setAnsiDefaultFormat(format, defaults);
    cursor.setCharFormat(format);
}

QString keepAnsiColors(const QStringView text)
{
    QString result;
    foreach_regex(
        getEscapeRegex(),
        text,
        [&result](const QStringView escape) {
            if (isAnsiColor(escape)) {
                result += escape;
            }
        },
        [&result](const QStringView plain) { result += plain; });
    return result;
}

void AnsiTextToDocument::displayText(const QStringView input_str)
{
    // ANSI codes are formatted as the following:
    // escape + [ + n1 (+ n2) + m
    // OSC sequences (ESC ] ... terminated by BEL or ESC \) are matched first.
    const QRegularExpression &ansi_regex = getEscapeRegex();
    static const QRegularExpression url_regex{
        R"regex(https?:\/\/(www\.)?[-a-zA-Z0-9@:%._\+~#=]{1,256}\.[a-zA-Z0-9()]{1,6}\b([-a-zA-Z0-9()@:%_\+.~#?&//=]*))regex"};

    // REVISIT: should we even bother supporting backspaces?
    //
    // QTextEdit is not a terminal, so it doesn't really have the concept of a mutable text buffer
    // where you can backspace and then later overwrite the previous letter with something else.
    //
    // (Yes, technically we could abuse the cursor this to achieve a similar result, but the
    // cursor is used in multiple functions, so that might be too fragile.)
    //
    // Current solution: count the backspace, and remove the previous character once more text
    // arrives.
    //
    // MUME could send a telnet event that signals that the player is waiting,
    // and then we could display the waiting state some other way.
    //
    // Or we could just ignore the backspaces and display "\|/-" instead of the animation.

    static const volatile bool allow_backspaces = true;

    // note: debug_backspaces effectively implies allow_backspaces == false,
    // because writes "(Backspace)" instead of a backspace character, and then it leaves both
    // "(Backspace)" and the letter that would have been removed by the backspace operation.
    static const volatile bool debug_backspaces = false;

    auto try_remove_backspace = [this]() {
        // A backspace never reaches back into the previous line.
        for (; pendingBackspaces > 0 && cursor.positionInBlock() > 0; --pendingBackspaces) {
            cursor.deletePreviousChar();
        }
        pendingBackspaces = 0;
    };

    auto clear_line = [this]() {
        cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        pendingBackspaces = 0;
    };

    auto try_carriage_return = [this, &clear_line](const QStringView text) {
        if (!std::exchange(pendingCarriageReturn, false)) {
            return;
        }
        if (!text.startsWith(char_consts::C_NEWLINE)) {
            clear_line(); // otherwise it's just CR LF
        }
    };

    auto add_raw = [this,
                    &try_carriage_return,
                    &try_remove_backspace](const QStringView text, const QTextCharFormat &withFmt) {
        if (text.isEmpty()) {
            return;
        }
        try_carriage_return(text);
        try_remove_backspace();
        cursor.insertText(text.toString(), withFmt);
    };

    auto try_add_backspace = [this, &add_raw]() {
        if (debug_backspaces) {
            add_raw(u"(BACKSPACE)", {});
            return;
        }

        if (allow_backspaces && pendingBackspaces < cursor.positionInBlock()) {
            ++pendingBackspaces;
        }
    };

    // Keep the surrounding format (font, size, ANSI attributes), so links stay aligned.
    auto linkFormatFor = [this](const QString &href) {
        QTextCharFormat linkFormat = format;
        linkFormat.setAnchor(true);
        linkFormat.setAnchorHref(href);
        // Readable form, as browsers show it: decoded %XX, suspicious hostnames as punycode.
        linkFormat.setToolTip(QUrl{href}.toDisplayString());
        linkFormat.setForeground(QColor(Qt::cyan));
        linkFormat.setBackground(QColor(0x00, 0x33, 0x33));
        linkFormat.setFontUnderline(true);
        return linkFormat;
    };

    auto add_formatted = [this, &add_raw, &linkFormatFor](const QStringView text) {
        if (oscLinkHref) {
            add_raw(text, linkFormatFor(*oscLinkHref));
            return;
        }
        if (!linkify) {
            add_raw(text, format);
            return;
        }

        mmqt::foreach_regex(
            url_regex,
            text,
            [&add_raw, &linkFormatFor](const QStringView url) {
                const auto href = QString::fromUtf8(QUrl::fromUserInput(url.toString()).toEncoded());
                add_raw(url, linkFormatFor(href));
            },
            [this, &add_raw](const QStringView non_url) { add_raw(non_url, format); });
    };

    // One edit block, so a shown document is laid out once rather than after every insert,
    // which is quadratic in the runs on a line with many colour changes.
    cursor.beginEditBlock();

    // Display text using a cursor
    mmqt::foreach_regex(
        ansi_regex,
        input_str,
        [this, &add_raw, &clear_line](const QStringView ansiStr) {
            assert(!ansiStr.isEmpty() && ansiStr.front() == char_consts::C_ESC);
            if (ansiStr.startsWith(u"\x1B]")) {
                // OSC: only OSC 8 hyperlinks are supported; other OSC sequences are dropped.
                if (const auto uri = parseOsc8Uri(ansiStr)) {
                    oscLinkHref = uri->isEmpty() ? std::nullopt : toLinkHref(*uri);
                }
                return;
            }
            if (mmqt::isAnsiColor(ansiStr)) {
                if (auto optNewColor = mmqt::parseAnsiColor(currentAnsi, ansiStr)) {
                    currentAnsi = updateAnsiFormat(format, defaults, currentAnsi, *optNewColor);
                }
            } else if (mmqt::isAnsiEraseLine(ansiStr)) {
                if (std::exchange(pendingCarriageReturn, false)) {
                    clear_line();
                    return;
                }
                if (pendingBackspaces > 0) {
                    // as before backspaces were counted, when this erased the backspace itself
                    --pendingBackspaces;
                    return;
                }
                cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, 1);
                cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
                cursor.removeSelectedText();
            } else {
                add_raw(u"<ESC>", {});
                if (ansiStr.length() > 1) {
                    add_raw(ansiStr.mid(1), format);
                }
            }
        },
        [this, &try_add_backspace, &add_formatted](QStringView textStr) {
            // Telnet sends a bare carriage return as CR NUL.
            QString withoutNul;
            if (textStr.contains(QChar{char_consts::C_NUL})) {
                withoutNul = textStr.toString();
                withoutNul.remove(QChar{char_consts::C_NUL});
                textStr = withoutNul;
            }
            foreach_char(
                QChar{char_consts::C_CARRIAGE_RETURN},
                textStr,
                [this]() { pendingCarriageReturn = true; },
                [&try_add_backspace, &add_formatted](const QStringView text) {
                    foreach_backspace(text, try_add_backspace, add_formatted);
                });
        });

    cursor.endEditBlock();
}

void AnsiTextToDocument::limitScrollback(const int lineLimit)
{
    QTextDocument &document = deref(cursor.document());
    const int lineCount = document.lineCount();
    if (lineCount > lineLimit) {
        const int trimLines = lineCount - lineLimit;
        cursor.movePosition(QTextCursor::Start);
        cursor.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, trimLines);
        cursor.removeSelectedText();
        cursor.movePosition(QTextCursor::End);
    }
}

} // namespace mmqt
