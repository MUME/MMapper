// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "graphicspage.h"

#include "../configuration/configuration.h"
#include "../display/Filenames.h"
#include "../global/utils.h"
#include "../global/window_utils.h"
#include "../opengl/OpenGLConfig.h"
#include "AdvancedGraphics.h"
#include "ui_graphicspage.h"

#include <memory>

#include <QString>
#include <QtGui>
#include <QtWidgets>

static void setIconColor(QPushButton *const button, const XNamedColor &namedColor)
{
    QPixmap bgPix(16, 16);
    bgPix.fill(namedColor.getColor().getQColor());
    button->setIcon(QIcon(bgPix));
}

GraphicsPage::GraphicsPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::GraphicsPage)
{
    ui->setupUi(this);

    m_advanced = std::make_unique<AdvancedGraphicsGroupBox>(deref(ui->groupBox_Advanced));

    connect(ui->bgChangeColor, &QAbstractButton::clicked, this, [this]() {
        changeColorClicked(setConfig().canvas.backgroundColor, ui->bgChangeColor);
    });
    connect(ui->darkPushButton, &QAbstractButton::clicked, this, [this]() {
        changeColorClicked(setConfig().canvas.roomDarkColor, ui->darkPushButton);
    });
    connect(ui->darkLitPushButton, &QAbstractButton::clicked, this, [this]() {
        changeColorClicked(setConfig().canvas.roomDarkLitColor, ui->darkLitPushButton);
    });
    connect(ui->connectionNormalPushButton, &QAbstractButton::clicked, this, [this]() {
        changeColorClicked(setConfig().canvas.connectionNormalColor, ui->connectionNormalPushButton);
    });
    connect(ui->antialiasingSamplesComboBox,
            &QComboBox::currentTextChanged,
            this,
            [this](const QString & /*text*/) {
                if (ui->antialiasingSamplesComboBox->isEnabled()) {
                    setConfig().canvas.antialiasingSamples.set(
                        ui->antialiasingSamplesComboBox
                            ->itemData(ui->antialiasingSamplesComboBox->currentIndex())
                            .toInt());
                    graphicsSettingsChanged();
                }
            });
    connect(ui->renderScaleComboBox,
            &QComboBox::currentTextChanged,
            this,
            [this](const QString & /*text*/) {
                if (ui->renderScaleComboBox->isEnabled()) {
                    const int scale = ui->renderScaleComboBox
                                          ->itemData(ui->renderScaleComboBox->currentIndex())
                                          .toInt();
                    if (scale > 0) {
                        setConfig().canvas.renderScale.set(scale);
                        syncAntialiasingSamplesComboBox();
                        graphicsSettingsChanged();
                    }
                }
            });
    connect(ui->trilinearFilteringCheckBox, &QCheckBox::stateChanged, this, [this](int /*unused*/) {
        setConfig().canvas.trilinearFiltering.set(ui->trilinearFilteringCheckBox->isChecked());
        graphicsSettingsChanged();
    });

    connect(ui->drawUnsavedChanges, &QCheckBox::stateChanged, this, [this](int /*unused*/) {
        setConfig().canvas.showUnsavedChanges.set(ui->drawUnsavedChanges->isChecked());
        graphicsSettingsChanged();
    });
    connect(ui->drawNeedsUpdate,
            &QCheckBox::stateChanged,
            this,
            &GraphicsPage::slot_drawNeedsUpdateStateChanged);
    connect(ui->drawNotMappedExits,
            &QCheckBox::stateChanged,
            this,
            &GraphicsPage::slot_drawNotMappedExitsStateChanged);
    connect(ui->drawDoorNames,
            &QCheckBox::stateChanged,
            this,
            &GraphicsPage::slot_drawDoorNamesStateChanged);
    connect(ui->drawUpperLayersTextured,
            &QCheckBox::stateChanged,
            this,
            &GraphicsPage::slot_drawUpperLayersTexturedStateChanged);

    connect(ui->mapFontPushButton, &QAbstractButton::clicked, this, [this]() {
        const auto &canvas = getConfig().canvas;
        const QFont currentFont(canvas.mapFontFamily.get(), canvas.mapFontPointSize.get());
        mmqt::showFontDialog(this,
                             currentFont,
                             QStringLiteral("Select Map Font"),
                             {},
                             [this](const QFont &newFont) {
                                 setConfig().canvas.mapFontFamily.set(newFont.family());
                                 setConfig().canvas.mapFontPointSize.set(newFont.pointSize());
                                 syncMapFontButton();
                                 graphicsSettingsChanged();
                             });
    });

    connect(ui->weatherAtmosphereSlider, &QSlider::valueChanged, this, [this](const int value) {
        setConfig().canvas.weatherAtmosphereIntensity.set(value);
        graphicsSettingsChanged();
    });

    connect(ui->weatherPrecipitationSlider, &QSlider::valueChanged, this, [this](const int value) {
        setConfig().canvas.weatherPrecipitationIntensity.set(value);
        graphicsSettingsChanged();
    });

    connect(ui->weatherTimeOfDaySlider, &QSlider::valueChanged, this, [this](const int value) {
        setConfig().canvas.weatherTimeOfDayIntensity.set(value);
        graphicsSettingsChanged();
    });

    connect(ui->seasonalTilesetComboBox,
            &QComboBox::currentIndexChanged,
            this,
            [this](const int index) {
                if (ui->seasonalTilesetComboBox->isEnabled() && index >= 0) {
                    const int val = ui->seasonalTilesetComboBox->itemData(index).toInt();
                    setConfig().canvas.seasonalTileset.set(static_cast<SeasonalTilesetEnum>(val));
                    graphicsSettingsChanged();
                }
            });

    connect(m_advanced.get(),
            &AdvancedGraphicsGroupBox::sig_graphicsSettingsChanged,
            this,
            &GraphicsPage::slot_graphicsSettingsChanged);
}

GraphicsPage::~GraphicsPage()
{
    delete ui;
}

void GraphicsPage::slot_loadConfig()
{
    const auto &settings = getConfig().canvas;
    setIconColor(ui->bgChangeColor, settings.backgroundColor);
    setIconColor(ui->darkPushButton, settings.roomDarkColor);
    setIconColor(ui->darkLitPushButton, settings.roomDarkLitColor);
    setIconColor(ui->connectionNormalPushButton, settings.connectionNormalColor);

    {
        ui->renderScaleComboBox->setEnabled(false);
        ui->renderScaleComboBox->clear();
        static constexpr std::array<int, 3> scales{50, 75, 100};
        for (const int s : scales) {
            QString label = QString("%1%").arg(s);
            if (s == 100) {
                label += " (Native)";
            }
            ui->renderScaleComboBox->addItem(label, s);
        }
        const int currentScale = settings.renderScale.get();
        const int index = utils::clampNonNegative(
            ui->renderScaleComboBox->findData(QVariant(currentScale), Qt::UserRole));
        ui->renderScaleComboBox->setCurrentIndex(index);
        ui->renderScaleComboBox->setEnabled(true);
    }

    {
        ui->antialiasingSamplesComboBox->setEnabled(false);
        ui->antialiasingSamplesComboBox->clear();
        const int maxSamples = OpenGLConfig::getMaxSamples();
        for (int i = 0; i <= maxSamples; i *= 2) {
            ui->antialiasingSamplesComboBox->addItem(i != 0 ? QString("%1x").arg(i) : "Off", i);
            if (i == 0) {
                i = 1;
            }
        }
        syncAntialiasingSamplesComboBox();
    }

    ui->trilinearFilteringCheckBox->setChecked(settings.trilinearFiltering.get());

    ui->drawUnsavedChanges->setChecked(settings.showUnsavedChanges.get());
    ui->drawNeedsUpdate->setChecked(settings.showMissingMapId.get());
    ui->drawNotMappedExits->setChecked(settings.showUnmappedExits.get());
    ui->drawDoorNames->setChecked(settings.drawDoorNames);

    syncMapFontButton();

    ui->weatherAtmosphereSlider->setValue(settings.weatherAtmosphereIntensity.get());
    ui->weatherPrecipitationSlider->setValue(settings.weatherPrecipitationIntensity.get());
    ui->weatherTimeOfDaySlider->setValue(settings.weatherTimeOfDayIntensity.get());

    slot_refreshSeasonalTilesets();
}

void GraphicsPage::slot_refreshSeasonalTilesets()
{
    const auto &settings = getConfig().canvas;
    {
        auto &combo = deref(ui->seasonalTilesetComboBox);
        combo.setEnabled(false);
        combo.clear();
        // The seasonal art ships in the images assets (or a user's resources directory);
        // only offer it when it is actually present.
        const bool seasonalAvailable = areSeasonalTilesetsAvailable();
        if (seasonalAvailable) {
            combo.addItem(tr("Auto (Follow MUME clock)"),
                          static_cast<int>(SeasonalTilesetEnum::Auto));
            combo.addItem(tr("Off (Original tileset)"), static_cast<int>(SeasonalTilesetEnum::Off));
            combo.addItem(tr("Spring"), static_cast<int>(SeasonalTilesetEnum::Spring));
            combo.addItem(tr("Summer"), static_cast<int>(SeasonalTilesetEnum::Summer));
            combo.addItem(tr("Autumn"), static_cast<int>(SeasonalTilesetEnum::Autumn));
            combo.addItem(tr("Winter"), static_cast<int>(SeasonalTilesetEnum::Winter));
        } else {
            combo.addItem(tr("Off (Original tileset)"), static_cast<int>(SeasonalTilesetEnum::Off));
        }
        const int current = static_cast<int>(settings.seasonalTileset.get());
        const int idx = utils::clampNonNegative(combo.findData(QVariant(current), Qt::UserRole));
        combo.setCurrentIndex(idx);
        combo.setEnabled(seasonalAvailable);
        combo.setToolTip(seasonalAvailable
                             ? QString{}
                             : tr("No seasonal tilesets are installed; only the original tileset "
                                  "is available."));
    }
}

void GraphicsPage::syncAntialiasingSamplesComboBox()
{
    // Shows "Off" while the render scale is below 100% (MapCanvas ignores
    // MSAA there) without touching the stored setting: the combo's handler
    // only writes to the config while the combo is enabled, so it is
    // disabled before its index changes.
    const auto &settings = getConfig().canvas;
    const bool scaled = settings.renderScale.get() < 100;
    auto &combo = deref(ui->antialiasingSamplesComboBox);
    combo.setEnabled(false);
    const int effectiveSamples = scaled ? 0 : settings.antialiasingSamples.get();
    const auto samples = std::min(effectiveSamples, OpenGLConfig::getMaxSamples());
    combo.setCurrentIndex(utils::clampNonNegative(combo.findData(QVariant(samples), Qt::UserRole)));
    combo.setEnabled(!scaled);
    combo.setToolTip(scaled ? "Anti-aliasing (MSAA) is disabled when Render Scale is below 100%."
                            : "");
}

void GraphicsPage::syncMapFontButton()
{
    const auto &canvas = getConfig().canvas;
    ui->mapFontPushButton->setText(
        QString("%1 %2pt").arg(canvas.mapFontFamily.get()).arg(canvas.mapFontPointSize.get()));
}

void GraphicsPage::changeColorClicked(XNamedColor &namedColor, QPushButton *const pushButton)
{
    const QColor origColor = namedColor.getColor().getQColor();
    mmqt::showColorDialog(this,
                          origColor,
                          tr("Select Color"),
                          [this, &namedColor, pushButton, origColor](const QColor &newColor) {
                              if (newColor != origColor) {
                                  namedColor = Color(newColor);
                                  setIconColor(pushButton, namedColor);
                                  graphicsSettingsChanged();
                              }
                          });
}

void GraphicsPage::slot_drawNeedsUpdateStateChanged(int /*unused*/)
{
    setConfig().canvas.showMissingMapId.set(ui->drawNeedsUpdate->isChecked());
    graphicsSettingsChanged();
}

void GraphicsPage::slot_drawNotMappedExitsStateChanged(int /*unused*/)
{
    setConfig().canvas.showUnmappedExits.set(ui->drawNotMappedExits->isChecked());
    graphicsSettingsChanged();
}

void GraphicsPage::slot_drawDoorNamesStateChanged(int /*unused*/)
{
    setConfig().canvas.drawDoorNames = ui->drawDoorNames->isChecked();
    graphicsSettingsChanged();
}

void GraphicsPage::slot_drawUpperLayersTexturedStateChanged(int /*unused*/)
{
    setConfig().canvas.drawUpperLayersTextured = ui->drawUpperLayersTextured->isChecked();
    graphicsSettingsChanged();
}
