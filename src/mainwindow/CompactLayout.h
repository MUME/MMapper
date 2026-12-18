#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <QDockWidget>
#include <QMainWindow>
#include <QSize>

// Layout policy for small (phone-sized) windows, shared by whatever shell
// hosts the UI; the shell decides how to realize it (see
// MainWindow::setCompactLayout()).
namespace CompactLayout {

// A screen narrower or shorter than this (logical pixels) starts in the
// compact layout: a single menu, one panel at a time, no toolbars.
static constexpr const int MIN_WIDTH = 720;
static constexpr const int MIN_HEIGHT = 480;

// Share of the window height given to the client (terminal) panel while
// compact; the map gets what remains.
static constexpr const double CLIENT_HEIGHT_FRACTION = 0.55;

// Font scale for the panel tab strip while compact, so the tabs are large
// enough for a finger.
static constexpr const double TAB_FONT_SCALE = 1.4;

// How panels may be moved. Expanded, they go on any side and are split side by
// side or stacked within a side (AllowNestedDocks), not only tabbed together; with
// GroupedDragging a tab can be dragged out of its tab strip on its own, a panel's
// title bar moves its whole tab group, and a floating window can hold several
// tabbed panels. Compact is a predefined layout with nothing to drag: Qt's default.
NODISCARD constexpr QMainWindow::DockOptions dockOptions(const bool compact) noexcept
{
    constexpr QMainWindow::DockOptions predefined = QMainWindow::AnimatedDocks
                                                    | QMainWindow::AllowTabbedDocks;
    return compact ? predefined
                   : predefined | QMainWindow::AllowNestedDocks | QMainWindow::GroupedDragging;
}

NODISCARD constexpr bool isCompact(const QSize size) noexcept
{
    return size.width() < MIN_WIDTH || size.height() < MIN_HEIGHT;
}

// The size the policy is applied to. A window can't usefully exceed its
// screen, but the expanded layout's minimum size can force it to (phones),
// and it is that minimum the decision is about to change, so the screen
// bounds the window size.
NODISCARD constexpr QSize probeSize(const QSize window, const QSize screen) noexcept
{
    return screen.isValid() ? window.boundedTo(screen) : window;
}

NODISCARD constexpr int clientHeight(const QSize size) noexcept
{
    return static_cast<int>(static_cast<double>(size.height()) * CLIENT_HEIGHT_FRACTION);
}

// Tabs every docked panel into the group at the bottom. A stored state predates any panel
// added since it was saved, and restoreState() leaves such a panel where it was, which may
// be beside the group as well as elsewhere.
template<typename Docks>
void tabIntoBottomGroup(QMainWindow &window, const Docks &docks)
{
    const auto isAtBottom = [&window](QDockWidget *const dock) {
        return !dock->isFloating() && window.dockWidgetArea(dock) == Qt::BottomDockWidgetArea;
    };
    QDockWidget *group = nullptr;
    for (QDockWidget *const dock : docks) {
        if (isAtBottom(dock) && !window.tabifiedDockWidgets(dock).isEmpty()) {
            group = dock;
            break;
        }
    }
    for (QDockWidget *const dock : docks) {
        if (group == nullptr && isAtBottom(dock)) {
            group = dock;
        }
    }
    for (QDockWidget *const dock : docks) {
        if (dock->isFloating() || dock == group
            || (group != nullptr && window.tabifiedDockWidgets(group).contains(dock))) {
            continue;
        }
        window.addDockWidget(Qt::BottomDockWidgetArea, dock);
        if (group != nullptr) {
            window.tabifyDockWidget(group, dock);
        } else {
            group = dock;
        }
    }
}

} // namespace CompactLayout
