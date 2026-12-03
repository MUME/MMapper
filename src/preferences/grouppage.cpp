// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2025 The MMapper Authors

#include "grouppage.h"

#include "../configuration/configuration.h"
#include "ui_grouppage.h"

#include <cstdlib>
#include <limits>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QPixmap>
#include <QPushButton>
#include <QSignalBlocker>

GroupPage::GroupPage(QWidget *const parent)
    : QWidget(parent)
    , ui(new Ui::GroupPage)
{
    ui->setupUi(this);

    connect(ui->yourColorPushButton, &QPushButton::clicked, this, &GroupPage::slot_chooseColor);

    connect(ui->npcOverrideColorCheckBox, &QCheckBox::stateChanged, this, [this](int checked) {
        setConfig().groupManager.npcColorOverride = checked;
        emit sig_groupSettingsChanged();
    });
    connect(ui->npcOverrideColorPushButton,
            &QPushButton::clicked,
            this,
            &GroupPage::slot_chooseNpcOverrideColor);

    connect(ui->npcSortBottomCheckbox, &QCheckBox::stateChanged, this, [this](int checked) {
        setConfig().groupManager.npcSortBottom = checked;
        emit sig_groupSettingsChanged();
    });
    connect(ui->npcHideCheckbox, &QCheckBox::stateChanged, this, [this](int checked) {
        setConfig().groupManager.npcHide = checked;
        emit sig_groupSettingsChanged();
    });

    connect(ui->showPortraitsCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        setConfig().groupManager.showPortraits = checked;
        emit sig_groupSettingsChanged();
    });

    connect(ui->showMapPortraitsCheckBox, &QCheckBox::toggled, this, [this](bool checked) {
        setConfig().groupManager.showMapPortraits = checked;
        emit sig_groupSettingsChanged();
    });

    for (const int size : {16, 32, 48, 64}) {
        ui->portraitSizeComboBox->addItem(tr("%1 px").arg(size), size);
    }
    connect(ui->portraitSizeComboBox,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](int index) {
                const int size = ui->portraitSizeComboBox->itemData(index).toInt();
                if (size > 0) {
                    setConfig().groupManager.portraitSize = size;
                    emit sig_groupSettingsChanged();
                }
            });

    slot_loadConfig();
}

GroupPage::~GroupPage()
{
    delete ui;
}

void GroupPage::slot_loadConfig()
{
    const auto &settings = getConfig().groupManager;

    QPixmap yourPix(16, 16);
    yourPix.fill(settings.color);
    ui->yourColorPushButton->setIcon(QIcon(yourPix));

    ui->npcOverrideColorCheckBox->setChecked(settings.npcColorOverride);

    QPixmap npcOverridePix(16, 16);
    npcOverridePix.fill(settings.npcColor);
    ui->npcOverrideColorPushButton->setIcon(QIcon(npcOverridePix));

    ui->npcSortBottomCheckbox->setChecked(settings.npcSortBottom);
    ui->npcHideCheckbox->setChecked(settings.npcHide);

    ui->showPortraitsCheckBox->setChecked(settings.showPortraits);
    ui->showMapPortraitsCheckBox->setChecked(settings.showMapPortraits);
    // block signals so loading doesn't write the value straight back
    const QSignalBlocker blocker(ui->portraitSizeComboBox);
    // a hand-edited config may hold a size that isn't listed; show the nearest one
    int portraitSizeIndex = 0;
    int bestDistance = std::numeric_limits<int>::max();
    for (int i = 0; i < ui->portraitSizeComboBox->count(); ++i) {
        const int distance = std::abs(ui->portraitSizeComboBox->itemData(i).toInt()
                                      - settings.portraitSize);
        if (distance < bestDistance) {
            bestDistance = distance;
            portraitSizeIndex = i;
        }
    }
    ui->portraitSizeComboBox->setCurrentIndex(portraitSizeIndex);
}

void GroupPage::slot_chooseColor()
{
    const QColor color = QColorDialog::getColor(getConfig().groupManager.color,
                                                this,
                                                tr("Select Your Color"));

    if (color.isValid()) {
        setConfig().groupManager.color = color;
        slot_loadConfig();
        emit sig_groupSettingsChanged();
    }
}

void GroupPage::slot_chooseNpcOverrideColor()
{
    const QColor color = QColorDialog::getColor(getConfig().groupManager.npcColor,
                                                this,
                                                tr("Select NPC Override Color"));

    if (color.isValid()) {
        setConfig().groupManager.npcColor = color;
        slot_loadConfig();
        emit sig_groupSettingsChanged();
    }
}
