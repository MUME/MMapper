// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Jan 'Kovis' Struhar <kovis@sourceforge.net> (Kovis)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)

#include "ansicombo.h"

#include "../configuration/configuration.h"
#include "../global/AnsiTextUtils.h"
#include "../global/TextUtils.h"

#include <cassert>
#include <memory>
#include <type_traits>

#include <QRegularExpression>
#include <QString>
#include <QtGui>
#include <QtWidgets>

AnsiCombo::AnsiCombo(const AnsiColor16LocationEnum mode, QWidget *const parent)
    : AnsiCombo(parent)
{
    initColours(mode);
}

AnsiCombo::AnsiCombo(QWidget *const parent)
    : super(parent)
{}

// The index of the extra entry, after "default" and the 16 colors.
static constexpr const int CUSTOM_INDEX = 17;

NODISCARD static QPixmap makeSwatch(const QColor &color)
{
    QPixmap pix(20, 20);
    pix.fill(color);
    // Draw border
    {
        QPainter paint(&pix);
        paint.setPen(Qt::black);
        paint.drawRect(0, 0, 19, 19);
    }
    return pix;
}

AnsiColorVariant AnsiCombo::getColor() const
{
    const int idx = currentIndex();
    if (idx == CUSTOM_INDEX) {
        return m_custom;
    }
    return AnsiColorVariant{m_map.getItemAtUiIndex(static_cast<size_t>(idx)).color};
}

void AnsiCombo::setColor(const AnsiColorVariant &color)
{
    const bool custom = color.hasRGB() || (color.has256() && color.get256().color >= 16);
    if (!custom) {
        setCurrentIndex(static_cast<int>(m_map.getItem(toAnsiColor16(color)).ui_index));
        return;
    }

    m_custom = color;
    const QIcon swatch = makeSwatch(mmqt::decodeColor(color, Qt::black, false));
    const QString name = AnsiColorTables::getColorName(color);
    if (count() == CUSTOM_INDEX) {
        addItem(swatch, name);
    } else {
        setItemIcon(CUSTOM_INDEX, swatch);
        setItemText(CUSTOM_INDEX, name);
    }
    setCurrentIndex(CUSTOM_INDEX);
}

NODISCARD static AnsiCombo::AnsiItem initAnsiItem(const AnsiColorTables::Entry &tableEntry,
                                                  const AnsiColor16LocationEnum mode)
{
    // The "no color" swatch's fill has no genuine ANSI color to draw, so it
    // falls back to black for foreground and white for background, just to
    // visually distinguish the two combos' "default" rows.
    const auto defColor = mode == AnsiColor16LocationEnum::Foreground ? AnsiColor16Enum::black
                                                                      : AnsiColor16Enum::white;
    AnsiCombo::AnsiItem retVal;
    retVal.color = tableEntry.color;
    retVal.loc = mode;
    retVal.picture = makeSwatch(mmqt::toQColor(tableEntry.color.color.value_or(defColor)));
    retVal.description = tableEntry.description;
    return retVal;
}

void AnsiCombo::initColours(const AnsiColor16LocationEnum change)
{
    m_mode = change;
    m_map.clear();
    clear();

    auto add = [this](AnsiCombo::AnsiItem item) {
        m_map.insert(item);
        const auto &found = m_map.getItem(item.color);
        QVariant userData = static_cast<int>(found.ui_index);
        addItem(item.picture, item.description, userData);
    };

    for (const AnsiColorTables::Entry &entry : AnsiColorTables::colorTable()) {
        add(initAnsiItem(entry, m_mode));
    }

    this->setColor(AnsiColorVariant{});
}

AnsiCombo::AnsiColor AnsiCombo::colorFromString(const QString &colString)
{
    return AnsiColorTables::colorFromString(colString);
}

// TODO: move this some place more appropriate.
template<typename Derived, typename Base>
NODISCARD static inline Derived *qdynamic_downcast(Base *ptr)
{
    static_assert(std::is_base_of_v<Base, Derived>);
    return qobject_cast<Derived *>(ptr);
}

void AnsiCombo::makeWidgetColoured(QWidget *const pWidget,
                                   const QString &ansiColor,
                                   const bool changeText)
{
    if (pWidget == nullptr) {
        assert(false);
        return;
    }

    AnsiColor color = colorFromString(ansiColor);
    QPalette palette = pWidget->palette();

    // crucial call to have background filled
    pWidget->setAutoFillBackground(true);

    // Unset colors are drawn in the client's own colors.
    const auto &client = getConfig().integratedClient;
    palette.setColor(QPalette::Window, mmqt::decodeColor(color.bg, client.backgroundColor, false));
    palette.setColor(QPalette::WindowText,
                     mmqt::decodeColor(color.fg, client.foregroundColor, false));

    pWidget->setPalette(palette);
    pWidget->setBackgroundRole(QPalette::Window);

    auto *pLabel = qdynamic_downcast<QLabel>(pWidget);
    if (pLabel == nullptr) {
        return;
    }

    const auto display_string = [&color, &changeText](auto labelText) -> QString {
        if (!changeText) {
            // Strip previous HTML entities
            QRegularExpression re(R"(</?[b|i|u]>)");
            labelText.replace(re, "");
            return labelText;
        }

        const bool hasBg = !color.bg.hasDefaultColor();
        const bool hasFg = !color.fg.hasDefaultColor();

        if (!hasFg && !hasBg) {
            return QString("default");
        } else if (hasFg && !hasBg) {
            return color.getFgName();
        } else if (!hasFg && hasBg) {
            return QString("on %2").arg(color.getBgName());
        } else {
            return QString("%1 on %2").arg(color.getFgName()).arg(color.getBgName());
        }
    };

    QString displayString = display_string(pLabel->text());

    if (color.bold) {
        displayString = QString("<b>%1</b>").arg(displayString);
    }
    if (color.italic) {
        displayString = QString("<i>%1</i>").arg(displayString);
    }
    if (color.underline) {
        displayString = QString("<u>%1</u>").arg(displayString);
    }

    pLabel->setText(displayString);
}
