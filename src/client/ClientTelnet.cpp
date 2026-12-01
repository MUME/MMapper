// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2002-2005 by Tomas Mecir - kmuddy@kmuddy.com
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "ClientTelnet.h"

#include "../configuration/configuration.h"
#include "../global/Version.h"
#include "../global/io.h"
#include "../global/utils.h"
#include "../proxy/NewEnviron.h"
#include "../proxy/TextCodec.h"
#include "../proxy/connectionlistener.h"

#include <limits>
#include <tuple>

#include <QByteArray>
#include <QHostAddress>
#include <QMessageLogContext>
#include <QObject>
#include <QString>

namespace { // anonymous

// MTTS capability bits reported via MNES
enum MttsBits : int {
    MTTS_ANSI = 1,
    MTTS_UTF8 = 4,
    MTTS_256_COLORS = 8,
    MTTS_TRUECOLOR = 256,
    MTTS_MNES = 512,
};

NODISCARD std::vector<new_environ::Variable> getMnesVariables()
{
    static constexpr int mtts = MTTS_ANSI | MTTS_UTF8 | MTTS_256_COLORS | MTTS_TRUECOLOR
                                | MTTS_MNES;
    auto var = [](const char *const name, QByteArray value, const bool isUserVar = false) {
        return new_environ::Variable{isUserVar, QByteArray{name}, std::move(value)};
    };
    // The built-in client always speaks UTF-8 to the proxy.
    return {var("CHARSET", "UTF-8"),
            var("CLIENT_NAME", "MMapper"),
            var("CLIENT_VERSION", QByteArray{getMMapperVersion()}),
            var("MTTS", QByteArray::number(mtts)),
            // not part of MNES, hence a USERVAR (as powwow sends it); the display renders
            // OSC 8 hyperlinks
            var("OSC_HYPERLINKS", "1", true),
            var("TERMINAL_TYPE", "ANSI-TRUECOLOR")};
}

} // namespace

ClientTelnetOutputs::~ClientTelnetOutputs() = default;

ClientTelnet::ClientTelnet(ClientTelnetOutputs &output)
    : AbstractTelnet(TextCodecStrategyEnum::FORCE_UTF_8, TelnetTermTypeBytes{"MMapper"})
    , m_output{output}
{
    auto &socket = m_socket;
    QObject::connect(&socket, &VirtualSocket::sig_connected, &m_dummy, [this]() { onConnected(); });
    QObject::connect(&socket, &VirtualSocket::sig_disconnected, &m_dummy, [this]() {
        onDisconnected();
    });

    QObject::connect(&socket, &QIODevice::readyRead, &m_dummy, [this]() { onReadyRead(); });
}

ClientTelnet::~ClientTelnet()
{
    m_socket.disconnectFromHost();
}

void ClientTelnet::connectToHost(ConnectionListener &listener)
{
    auto peerSocket = std::make_unique<VirtualSocket>();
    m_socket.connectToPeer(peerSocket.get());
    listener.startClient(std::move(peerSocket));
    onConnected();
}

void ClientTelnet::onConnected()
{
    reset();
    m_utf8Decoder.resetState();
    m_output.connected();
}

void ClientTelnet::disconnectFromHost()
{
    m_socket.disconnectFromHost();
}

void ClientTelnet::onDisconnected()
{
    reset();
    m_output.echoModeChanged(true);
    m_output.disconnected();
}

void ClientTelnet::sendToMud(const QString &data)
{
    submitOverTelnet(data, false);
}

void ClientTelnet::virt_sendRawData(const TelnetIacBytes &data)
{
    m_socket.write(data.getQByteArray());
}

void ClientTelnet::onWindowSizeChanged(const int width, const int height)
{
    auto &current = m_currentNaws;
    if (current.width == width && current.height == height) {
        return;
    }

    // remember the size - we'll need it if NAWS is currently disabled but will
    // be enabled. Also remember it if no connection exists at the moment;
    // we won't be called again when connecting
    current.width = width;
    current.height = height;

    if (getOptions().myOptionState[OPT_NAWS]) {
        // only if we have negotiated this option
        sendWindowSizeChanged(width, height);
    }
}

void ClientTelnet::onReadyRead()
{
    // REVISIT: check return value?
    std::ignore = io::readAllAvailable(m_socket, m_buffer, [this](const QByteArray &byteArray) {
        assert(!byteArray.isEmpty());
        onReadInternal(TelnetIacBytes{byteArray});
    });
}

void ClientTelnet::virt_sendToMapper(const RawBytes &data, bool /*goAhead*/)
{
    // The encoding for the built-in client is always Utf8.
    assert(getEncoding() == CharacterEncodingEnum::UTF8);
    QString out = m_utf8Decoder.decode(data.getQByteArray());

    // REVISIT: Why is virt_sendToMapper() calling sendToUser()? One needs to be renamed?
    m_output.sendToUser(out);
}

void ClientTelnet::virt_onNewEnvironEnabled()
{
    // Announce everything right away rather than waiting for SEND, so MUME knows
    // the client by the time it renders its login screen (as powwow does).
    sendNewEnviron(
        TelnetNewEnvironBytes{new_environ::encode(new_environ::INFO, getMnesVariables())});
}

void ClientTelnet::virt_receiveNewEnviron(const TelnetNewEnvironBytes &data)
{
    if (static_cast<uint8_t>(data.at(0)) != new_environ::SEND) {
        return;
    }
    sendNewEnviron(
        TelnetNewEnvironBytes{new_environ::makeReply(data.getQByteArray(), getMnesVariables())});
}

void ClientTelnet::virt_receiveEchoMode(const bool mode)
{
    m_output.echoModeChanged(mode);
}
