// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestAnsiColor.h"

#include "../src/configuration/configuration.h"
#include "../src/preferences/AnsiColorDialog.h"
#include "../src/preferences/AnsiColorTables.h"
#include "../src/preferences/ansicombo.h"

#include <optional>
#include <tuple>
#include <utility>

#include <QCheckBox>
#include <QColorDialog>
#include <QFont>
#include <QLabel>
#include <QPushButton>
#include <QtTest/QtTest>

void TestAnsiColor::initTestCase()
{
    setEnteredMain(); // required by getConfig()
}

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

    auto &client = setConfig().integratedClient;
    client.foregroundColor = QColor(Qt::black);
    client.backgroundColor = QColor(40, 50, 60);
    AnsiColorDialog dialog{"", nullptr};

    // The picker starts from the color on screen (the client's, when unset), but not from
    // black, where its color field could only give black. Accepting it unchanged changes
    // nothing.
    QCOMPARE(pick(dialog, "foregroundRgbButton", std::nullopt), QColor(254, 254, 254));
    QCOMPARE(pick(dialog, "backgroundRgbButton", std::nullopt), QColor(40, 50, 60));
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

    AnsiCombo::makeWidgetColoured(&label, "");
    QCOMPARE(label.text(), QString{"default"});

    AnsiCombo::makeWidgetColoured(&label, "[33m");
    QCOMPARE(label.text(), QString{"yellow"});

    AnsiCombo::makeWidgetColoured(&label, "[93;100m");
    QCOMPARE(label.text(), QString{"bright yellow on bright black"});
}

// The sample looks like the client: its font, and its colors where none are set.
void TestAnsiColor::testSampleMatchesClient()
{
    auto &client = setConfig().integratedClient;
    client.backgroundColor = QColor(1, 2, 3);
    client.foregroundColor = QColor(4, 5, 6);
    QFont font;
    font.setPointSize(23);
    client.font = font.toString();

    const AnsiColorDialog dialog{"", nullptr};
    const QLabel &sample = deref(dialog.findChild<QLabel *>("exampleLabel"));
    QCOMPARE(sample.font().pointSize(), 23);
    QCOMPARE(sample.palette().color(QPalette::Window), QColor(1, 2, 3));
    QCOMPARE(sample.palette().color(QPalette::WindowText), QColor(4, 5, 6));

    // The "default" rows' swatches show the same client colors.
    const auto swatchColor = [&dialog](const char *const name) {
        const AnsiCombo &combo = deref(dialog.findChild<AnsiCombo *>(name));
        return combo.itemIcon(0).pixmap(16, 16).toImage().pixelColor(8, 8);
    };
    QCOMPARE(swatchColor("foregroundAnsiCombo"), QColor(4, 5, 6));
    QCOMPARE(swatchColor("backgroundAnsiCombo"), QColor(1, 2, 3));

    const AnsiColorDialog red{"[31m", nullptr};
    const QLabel &redSample = deref(red.findChild<QLabel *>("exampleLabel"));
    QCOMPARE(redSample.palette().color(QPalette::Window), QColor(1, 2, 3));
    QCOMPARE(redSample.palette().color(QPalette::WindowText), mmqt::toQColor(AnsiColor16Enum::red));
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
