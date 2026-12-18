#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/macros.h"
#include "ui_graphicspage.h"

#include <memory>
#include <vector>

#include <QString>
#include <QWidget>
#include <QtCore>

class AdvancedGraphicsGroupBox;
class QObject;
class XNamedColor;

namespace Ui {
class GraphicsPage;
}

class NODISCARD_QOBJECT GraphicsPage final : public QWidget
{
    Q_OBJECT

public:
    explicit GraphicsPage(QWidget *parent);
    ~GraphicsPage() final;

private:
    void changeColorClicked(XNamedColor &color, QPushButton *pushButton);
    void syncAntialiasingSamplesComboBox();
    void syncMapFontButton();
    void graphicsSettingsChanged() { emit sig_graphicsSettingsChanged(); }
    Ui::GraphicsPage *const ui;
    std::unique_ptr<AdvancedGraphicsGroupBox> m_advanced;

signals:
    void sig_graphicsSettingsChanged();

public slots:
    void slot_loadConfig();
    // The seasonal tilesets may have become available (WASM: the asset manifest arrived).
    void slot_refreshSeasonalTilesets();
    void slot_drawNeedsUpdateStateChanged(bool);
    void slot_drawNotMappedExitsStateChanged(bool);
    void slot_drawDoorNamesStateChanged(bool);
    void slot_drawUpperLayersTexturedStateChanged(bool);
    // this slot just calls the signal... not useful
    void slot_graphicsSettingsChanged() { graphicsSettingsChanged(); }
};
