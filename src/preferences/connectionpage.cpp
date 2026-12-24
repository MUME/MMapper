// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "connectionpage.h"

#include "../configuration/configuration.h"
#include "ui_connectionpage.h"

#include <QSslSocket>
#include <QtWidgets>

ConnectionPage::ConnectionPage(QWidget *const parent)
    : QWidget(parent)
    , ui(new Ui::ConnectionPage)
{
    ui->setupUi(this);

    connect(ui->encryptionCheckBox, &QCheckBox::clicked, this, [](const bool checked) {
        setConfig().connection.tlsEncryption = checked;
    });
    connect(ui->requireVerifiedCheckBox, &QCheckBox::clicked, this, [](const bool checked) {
        setConfig().connection.requireVerified = checked;
    });

    connect(ui->localPort, QOverload<int>::of(&QSpinBox::valueChanged), this, [](const int value) {
        setConfig().connection.localPort = static_cast<uint16_t>(value);
    });
    connect(ui->proxyListensOnAnyInterfaceCheckBox,
            &QCheckBox::toggled,
            this,
            [](const bool checked) { setConfig().connection.proxyListensOnAnyInterface = checked; });
    connect(ui->proxyConnectionStatusCheckBox, &QCheckBox::toggled, this, [](const bool checked) {
        setConfig().connection.proxyConnectionStatus = checked;
    });

    ui->charsetComboBox->setItemData(0, static_cast<int>(CharacterEncodingEnum::UTF8));
    ui->charsetComboBox->setItemData(1, static_cast<int>(CharacterEncodingEnum::LATIN1));
    ui->charsetComboBox->setItemData(2, static_cast<int>(CharacterEncodingEnum::ASCII));
    connect(ui->charsetComboBox,
            QOverload<int>::of(&QComboBox::currentIndexChanged),
            this,
            [this](const int index) {
                const auto val = ui->charsetComboBox->itemData(index).toInt();
                setConfig().general.characterEncoding = static_cast<CharacterEncodingEnum>(val);
            });

    if constexpr (CURRENT_PLATFORM == PlatformEnum::Wasm) {
        // The browser takes care of the connection, and there is no local proxy.
        setDisabled(true);
    }
}

ConnectionPage::~ConnectionPage()
{
    delete ui;
}

void ConnectionPage::slot_loadConfig()
{
    const auto &config = getConfig();
    const auto &connection = config.connection;

    ui->localPort->setValue(connection.localPort);
#ifdef Q_OS_WASM
    ui->encryptionCheckBox->setChecked(true);
#else
    if (!QSslSocket::supportsSsl() && NO_WEBSOCKET) {
        ui->encryptionCheckBox->setEnabled(false);
        ui->encryptionCheckBox->setChecked(false);
    } else {
        ui->encryptionCheckBox->setChecked(connection.tlsEncryption);
    }
#endif
    ui->requireVerifiedCheckBox->setChecked(connection.requireVerified);
    ui->proxyListensOnAnyInterfaceCheckBox->setChecked(connection.proxyListensOnAnyInterface);
    ui->proxyConnectionStatusCheckBox->setChecked(connection.proxyConnectionStatus);
    const int charsetIndex = ui->charsetComboBox->findData(
        static_cast<int>(config.general.characterEncoding));
    if (charsetIndex >= 0) {
        ui->charsetComboBox->setCurrentIndex(charsetIndex);
    }
}
