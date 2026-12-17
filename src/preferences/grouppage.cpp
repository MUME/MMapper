// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2025 The MMapper Authors

#include "grouppage.h"

#include "../configuration/configuration.h"
#include "../global/utils.h"
#include "../global/window_utils.h"
#include "ui_grouppage.h"

#include <QCheckBox>
#include <QColor>
#include <QPushButton>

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

    slot_loadConfig();
}

GroupPage::~GroupPage()
{
    delete ui;
}

void GroupPage::slot_loadConfig()
{
    const auto &settings = getConfig().groupManager;

    mmqt::setButtonColor(deref(ui->yourColorPushButton), settings.color);

    ui->npcOverrideColorCheckBox->setChecked(settings.npcColorOverride);
    mmqt::setButtonColor(deref(ui->npcOverrideColorPushButton), settings.npcColor);

    ui->npcSortBottomCheckbox->setChecked(settings.npcSortBottom);
    ui->npcHideCheckbox->setChecked(settings.npcHide);
}

void GroupPage::slot_chooseColor()
{
    mmqt::showColorDialog(this,
                          getConfig().groupManager.color,
                          tr("Select Your Color"),
                          [this](const QColor &color) {
                              setConfig().groupManager.color = color;
                              slot_loadConfig();
                              emit sig_groupSettingsChanged();
                          });
}

void GroupPage::slot_chooseNpcOverrideColor()
{
    mmqt::showColorDialog(this,
                          getConfig().groupManager.npcColor,
                          tr("Select NPC Override Color"),
                          [this](const QColor &color) {
                              setConfig().groupManager.npcColor = color;
                              slot_loadConfig();
                              emit sig_groupSettingsChanged();
                          });
}
