// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Jan 'Kovis' Struhar <kovis@sourceforge.net> (Kovis)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "AnsiColorDialog.h"

#include "../configuration/configuration.h"
#include "../global/logging.h"
#include "ansicombo.h"
#include "ui_AnsiColorDialog.h"

#include <QColorDialog>
#include <QFont>

AnsiColorDialog::AnsiColorDialog(const QString &ansiString, QWidget *parent)
    : QDialog(parent)
    , m_resultAnsiString{ansiString}
    , m_ui(new Ui::AnsiColorDialog)
{
    auto &ui = deref(m_ui);
    ui.setupUi(this);

    // These colors are used for game text, so preview them in the client's font.
    QFont font;
    font.fromString(getConfig().integratedClient.font);
    ui.exampleLabel->setFont(font);

    AnsiCombo *const bg = ui.backgroundAnsiCombo;
    AnsiCombo *const fg = ui.foregroundAnsiCombo;

    bg->initColours(AnsiColor16LocationEnum::Background);
    fg->initColours(AnsiColor16LocationEnum::Foreground);

    slot_updateColors();

    auto connectCombo = [this](AnsiCombo *const combo) {
        connect(combo,
                QOverload<const QString &>::of(&QComboBox::textActivated),
                this,
                &AnsiColorDialog::ansiComboChange);
        if ((false)) {
            connect(combo,
                    QOverload<int>::of(&QComboBox::currentIndexChanged),
                    this,
                    &AnsiColorDialog::ansiComboChange);
        }
    };

    auto connectCheckBox = [this](QCheckBox *const checkBox) {
        connect(checkBox, &QAbstractButton::toggled, this, &AnsiColorDialog::ansiComboChange);
    };

    connectCombo(bg);
    connectCombo(fg);
    connectCheckBox(ui.boldCheckBox);
    connectCheckBox(ui.italicCheckBox);
    connectCheckBox(ui.underlineCheckBox);

    connect(ui.foregroundRgbButton, &QAbstractButton::clicked, this, [this]() {
        pickRgb(deref(deref(m_ui).foregroundAnsiCombo));
    });
    connect(ui.backgroundRgbButton, &QAbstractButton::clicked, this, [this]() {
        pickRgb(deref(deref(m_ui).backgroundAnsiCombo));
    });
}

void AnsiColorDialog::pickRgb(AnsiCombo &combo)
{
    // Start from the combo's swatch: an unset color's is black (text) or white (background).
    const AnsiColor16Enum unset = combo.getMode() == AnsiColor16LocationEnum::Foreground
                                      ? AnsiColor16Enum::black
                                      : AnsiColor16Enum::white;
    QColor current = mmqt::decodeColor(combo.getColor(), mmqt::toQColor(unset), false);
    // The picker's color field only changes hue and saturation, so from black every click
    // there gives black again: start bright instead. Not pure white, so that picking white
    // still counts as a change.
    if (current.value() == 0) {
        current = QColor(254, 254, 254);
    }
    auto *const picker = new QColorDialog(current, this);
    picker->setAttribute(Qt::WA_DeleteOnClose);
    connect(picker, &QColorDialog::colorSelected, this, [this, &combo, current](const QColor &color) {
        // Accepting without a change must not turn e.g. "default" into a 24-bit color.
        if (color.rgb() == current.rgb()) {
            return;
        }
        combo.setColor(AnsiColorVariant{AnsiColorRGB{static_cast<uint8_t>(color.red()),
                                                     static_cast<uint8_t>(color.green()),
                                                     static_cast<uint8_t>(color.blue())}});
        ansiComboChange();
    });
    picker->open(); // not exec(), which is unavailable on wasm
}

AnsiColorDialog::AnsiColorDialog(QWidget *parent)
    : AnsiColorDialog("[0m", parent)
{}

void AnsiColorDialog::getColor(const QString &ansiColor,
                               QWidget *parent,
                               std::function<void(QString)> callback)
{
    auto *dlg = new AnsiColorDialog(ansiColor, parent);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &QDialog::finished, [dlg, callback](int result) {
        if (result == QDialog::Accepted) {
            callback(dlg->getAnsiString());
        }
    });
    dlg->open();
}

AnsiColorDialog::~AnsiColorDialog() = default;

void AnsiColorDialog::slot_ansiComboChange()
{
    slot_generateNewAnsiColor();
    slot_updateColors();
}

void AnsiColorDialog::ansiComboChange()
{
    blockSignals(true);
    slot_ansiComboChange();
    blockSignals(false);
}

void AnsiColorDialog::slot_updateColors()
{
    auto &ui = deref(m_ui);
    AnsiCombo::makeWidgetColoured(ui.exampleLabel, m_resultAnsiString, false);

    AnsiCombo::AnsiColor color = AnsiCombo::colorFromString(m_resultAnsiString);

    ui.boldCheckBox->setChecked(color.bold);
    ui.italicCheckBox->setChecked(color.italic);
    ui.underlineCheckBox->setChecked(color.underline);

    QString toolTipString = m_resultAnsiString.isEmpty() ? "[0m" : m_resultAnsiString;
    ui.exampleLabel->setToolTip(toolTipString);

    ui.backgroundAnsiCombo->setColor(color.bg);
    ui.foregroundAnsiCombo->setColor(color.fg);
}

void AnsiColorDialog::slot_generateNewAnsiColor()
{
    auto &ui = deref(m_ui);
    m_resultAnsiString = AnsiColorTables::generateAnsiString(ui.foregroundAnsiCombo->getColor(),
                                                             ui.backgroundAnsiCombo->getColor(),
                                                             ui.boldCheckBox->isChecked(),
                                                             ui.italicCheckBox->isChecked(),
                                                             ui.underlineCheckBox->isChecked());

    if ((false)) {
        MMLOG() << "new ansi string " << mmqt::toStdStringUtf8(m_resultAnsiString);
    }
}
