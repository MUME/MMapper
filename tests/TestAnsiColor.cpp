// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestAnsiColor.h"

#include "../src/preferences/AnsiColorDialog.h"
#include "../src/preferences/AnsiColorTables.h"
#include "../src/preferences/ansicombo.h"

#include <optional>
#include <tuple>
#include <utility>

#include <QCheckBox>
#include <QColorDialog>
#include <QLabel>
#include <QPushButton>
#include <QtTest/QtTest>

// The colors the dialog offers survive a round trip through the stored string.
void TestAnsiColor::testRoundTrip()
{
    for (const char *const code :
         {"[31m", "[91m", "[38;5;208m", "[38;2;64;224;208m", "[1;38;2;1;2;3;48;2;4;5;6m"}) {
        const auto parsed = AnsiColorTables::colorFromString(code);
        QCOMPARE(AnsiColorTables::generateAnsiString(parsed.fg,
                                                     parsed.bg,
                                                     parsed.bold,
                                                     parsed.italic,
                                                     parsed.underline),
                 QString{code});
        // Changing a style rebuilds the string from the widgets, colors included.
        AnsiColorDialog dialog{code, nullptr};
        auto *const underline = dialog.findChild<QCheckBox *>("underlineCheckBox");
        QVERIFY(underline != nullptr);
        underline->setChecked(true);
        QCOMPARE(dialog.getAnsiString(),
                 AnsiColorTables::generateAnsiString(parsed.fg,
                                                     parsed.bg,
                                                     parsed.bold,
                                                     parsed.italic,
                                                     true));
        underline->setChecked(false);
        QCOMPARE(dialog.getAnsiString(), QString{code});
    }
}

void TestAnsiColor::testRgbPicker()
{
    const auto pick =
        [](AnsiColorDialog &dialog, const char *const button, const std::optional<QColor> &color) {
            deref(dialog.findChild<QPushButton *>(button)).click();
            QColorDialog &picker = deref(dialog.findChild<QColorDialog *>());
            const QColor initial = picker.currentColor();
            if (color) {
                picker.setCurrentColor(*color);
            }
            picker.accept();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return initial;
        };

    AnsiColorDialog dialog{"", nullptr};

    // The picker starts from the color on screen, but not from black, where its color
    // field could only give black. Accepting it unchanged changes nothing.
    QCOMPARE(pick(dialog, "foregroundRgbButton", std::nullopt), QColor(254, 254, 254));
    QCOMPARE(pick(dialog, "backgroundRgbButton", std::nullopt),
             mmqt::toQColor(AnsiColor16Enum::white));
    QCOMPARE(dialog.getAnsiString(), QString{});

    std::ignore = pick(dialog, "foregroundRgbButton", QColor(Qt::white));
    QCOMPARE(dialog.getAnsiString(), QString{"[38;2;255;255;255m"});

    std::ignore = pick(dialog, "foregroundRgbButton", QColor(64, 224, 208));
    QCOMPARE(dialog.getAnsiString(), QString{"[38;2;64;224;208m"});
}

void TestAnsiColor::testSwatch()
{
    QLabel label;
    AnsiCombo::makeWidgetColoured(&label, "[38;2;64;224;208m");
    QCOMPARE(label.palette().color(QPalette::WindowText), QColor(64, 224, 208));
    QCOMPARE(label.text(), QString{"#40e0d0"});

    AnsiCombo::makeWidgetColoured(&label, "[38;5;208m");
    QCOMPARE(label.text(), QString{"color 208 (#ff8700)"});
}

// 16 colors and the default look as they did before 24-bit support.
void TestAnsiColor::test16ColorsUnchanged()
{
    for (const auto &[code, fg] : {std::pair{"", AnsiColor16Enum::black},
                                   std::pair{"[32m", AnsiColor16Enum::green},
                                   std::pair{"[1;31m", AnsiColor16Enum::red},
                                   std::pair{"[93m", AnsiColor16Enum::YELLOW}}) {
        const auto parsed = AnsiColorTables::colorFromString(code);
        QCOMPARE(parsed.getFgColor(), mmqt::toQColor(fg));
        QCOMPARE(parsed.getBgColor(), mmqt::toQColor(AnsiColor16Enum::white));
    }
}

QTEST_MAIN(TestAnsiColor)
