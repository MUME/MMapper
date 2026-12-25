// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2024 The MMapper Authors

#include "window_utils.h"

#include "ConfigConsts-Computed.h"
#include "utils.h"

#include <QApplication>
#include <QColorDialog>
#include <QFont>
#include <QFontDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPoint>
#include <QPushButton>
#include <QScreen>
#include <QString>
#include <QWidget>

// NOLINTNEXTLINE (yes, recursion is the entire point)
void mmqt::rdisconnect(QObject *const obj)
{
    auto &o = deref(obj);
    for (QObject *const child : o.children()) {
        rdisconnect(child);
    }
    o.disconnect();
}

void mmqt::setWindowTitle2(QWidget &widget, const QString &program, const QString &title)
{
    // Maybe this should be a global config option?
    static const auto programFirst = utils::getEnvBool("MMAPPER_WINDOW_TITLE_PROGRAM_FIRST")
                                         .value_or(false);

    // Many programs show "filename - program", and that works well in some cases,
    // but in MMapper's case, the user does not have any control over the title
    // of a remote edit / view, so the message shown in the taskbar can be confusing.
    if (programFirst) {
        // Choosing program first gives "program - filename", which at least lets the user
        // see that it's a mmapper window:
        // "MMapper - untitled"
        // "MMapper Editor - Write your message to Gandalf."
        // "MMapper Viewer - View text..."
        widget.setWindowTitle(QString("%1 - %2").arg(program, title));
    } else {
        // "untitled - MMapper"
        // "Write your message to Gandalf. - MMapper Editor"
        // "View text... - MMapper Viewer"
        widget.setWindowTitle(QString("%1 - %2").arg(title, program));
    }
}

void mmqt::showFittedToScreen(QWidget &widget)
{
    const QScreen *const screen = widget.screen();
    if (screen != nullptr) {
        const QSize available = screen->availableGeometry().size();
        const QSize wanted = widget.sizeHint();
        if (wanted.width() > available.width() || wanted.height() > available.height()) {
            widget.showMaximized();
            return;
        }
    }
    widget.show();
}

namespace {
QMessageBox &showMessageBox(QWidget *const parent,
                            const QMessageBox::Icon icon,
                            const QString &title,
                            const QString &text)
{
    auto *const box = new QMessageBox(icon, title, text, QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
    return *box;
}
} // namespace

QMessageBox &mmqt::showInformation(QWidget *const parent, const QString &title, const QString &text)
{
    return showMessageBox(parent, QMessageBox::Information, title, text);
}

QMessageBox &mmqt::showWarning(QWidget *const parent, const QString &title, const QString &text)
{
    return showMessageBox(parent, QMessageBox::Warning, title, text);
}

QMessageBox &mmqt::showCritical(QWidget *const parent, const QString &title, const QString &text)
{
    return showMessageBox(parent, QMessageBox::Critical, title, text);
}

void mmqt::popupMenu(std::unique_ptr<QMenu> menu, const QPoint &globalPos)
{
    QMenu *const raw = menu.release();
    raw->setAttribute(Qt::WA_DeleteOnClose);
    raw->popup(globalPos);
}

QFontDialog &mmqt::showFontDialog(QWidget *const parent,
                                  const QFont &initial,
                                  const QString &title,
                                  const QFontDialog::FontDialogOptions options,
                                  std::function<void(const QFont &)> onAccepted)
{
    auto *const dialog = new QFontDialog(initial, parent);
    dialog->setWindowTitle(title);
    dialog->setOptions(options | QFontDialog::DontUseNativeDialog);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(dialog, &QFontDialog::fontSelected, dialog, std::move(onAccepted));
    dialog->open();
    return *dialog;
}

QColorDialog &mmqt::showColorDialog(QWidget *const parent,
                                    const QColor &initial,
                                    const QString &title,
                                    std::function<void(const QColor &)> onAccepted)
{
    auto *const dialog = new QColorDialog(initial, parent);
    dialog->setWindowTitle(title);
    if constexpr (CURRENT_PLATFORM == PlatformEnum::Mac) {
        dialog->setOption(QColorDialog::DontUseNativeDialog);
    }
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(dialog, &QColorDialog::colorSelected, dialog, std::move(onAccepted));
    dialog->open();
    return *dialog;
}

QPixmap mmqt::makeColorSwatch(const QColor &color)
{
    static constexpr int SIZE = 16;
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap pix((QSizeF(SIZE, SIZE) * ratio).toSize());
    pix.setDevicePixelRatio(ratio);
    pix.fill(Qt::transparent);

    QPainter painter(&pix);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::gray); // visible on both light and dark themes
    painter.setBrush(color);
    painter.drawRoundedRect(QRectF(0.5, 0.5, SIZE - 1, SIZE - 1), 3, 3);
    return pix;
}

void mmqt::setButtonColor(QPushButton &button, const QColor &color)
{
    button.setFixedSize(32, 20);
    button.setStyleSheet(QString("QPushButton { background-color: %1; border: 1px solid gray;"
                                 " border-radius: 4px; }"
                                 "QPushButton:hover { border-color: palette(highlight); }"
                                 "QPushButton:focus { border: 2px solid palette(highlight); }")
                             .arg(color.name()));
}
