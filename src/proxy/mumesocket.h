#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Ulf Hermann <ulfonk_mennhar@gmx.de> (Alve)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/AnsiTextUtils.h"
#include "../global/io.h"
#include "TaggedBytes.h"

#include <cstdint>
#include <memory>
#include <optional>

#include <QAbstractSocket>
#include <QByteArray>
#include <QObject>
#include <QScopedPointer>
#include <QSslSocket>
#include <QString>
#include <QTimer>
#include <QUrl>

#ifndef MMAPPER_NO_WEBSOCKET
#include <QWebSocket>
#endif

#ifndef Q_OS_WASM
class QSslError;
#endif

struct NODISCARD AnsiWarningMessage final
{
    AnsiColor16Enum fg = AnsiColor16Enum::WHITE;
    AnsiColor16Enum bg = AnsiColor16Enum::red;
    QString title;
    QString msg;
};

/// Describes a TLS certificate that failed verification.
struct NODISCARD RejectedCertificate final
{
    QString host;
    uint16_t port = 0;
    QString reason;
    QString expires;
    QByteArray sha256;

    NODISCARD QString getFingerprint() const;
};

struct NODISCARD MumeSocketOutputs
{
public:
    virtual ~MumeSocketOutputs();

public:
    void onConnected() { virt_onConnected(); }
    void onDisconnected() { virt_onDisconnected(); }
    void onSocketWarning(const AnsiWarningMessage &msg) { virt_onSocketWarning(msg); }
    void onSocketError(const QString &msg) { virt_onSocketError(msg); }
    void onSocketStatus(const QString &msg) { virt_onSocketStatus(msg); }
    /// The connection was refused before any game data was exchanged.
    void onCertificateRejected(const RejectedCertificate &cert)
    {
        virt_onCertificateRejected(cert);
    }
    void onProcessMudStream(const TelnetIacBytes &bytes) { virt_onProcessMudStream(bytes); }
    void onLog(const QString &msg) { virt_onLog(msg); }

private:
    virtual void virt_onConnected() = 0;
    virtual void virt_onDisconnected() = 0;
    virtual void virt_onSocketWarning(const AnsiWarningMessage &) = 0;
    virtual void virt_onSocketError(const QString & /*errorString*/) = 0;
    virtual void virt_onSocketStatus(const QString & /*statusString*/) = 0;
    virtual void virt_onCertificateRejected(const RejectedCertificate &) = 0;
    virtual void virt_onProcessMudStream(const TelnetIacBytes & /*buffer*/) = 0;
    virtual void virt_onLog(const QString &) = 0;
};

class MumeSocket;

class NODISCARD_QOBJECT MumeFallbackSocket final : public QObject
{
    Q_OBJECT

private:
    enum SocketTypeEnum { SSL, WEBSOCKET, INSECURE } m_state = SocketTypeEnum::SSL;
    QScopedPointer<MumeSocket> m_socket;
    std::unique_ptr<MumeSocketOutputs> m_wrapper;
    QTimer m_timer;
    MumeSocketOutputs &m_outputs;
    /// The server used by the current attempt; the settings may change in the meantime.
    QString m_host;
    uint16_t m_port = 0;
    QUrl m_webSocketUrl;
    /// The certificate refused by the most recent attempt; it's what the user may choose to accept.
    std::optional<RejectedCertificate> m_rejected;
    /// The user agreed to connect to a server that can't be verified.
    bool m_unverified = false;
    /// The current socket has connected successfully, even if it's since been lost.
    bool m_established = false;
    bool m_fallbackPending = false;
    /// The server could be reached, but the connection could not be encrypted.
    bool m_encryptionFailed = false;

public:
    explicit MumeFallbackSocket(QObject *parent, MumeSocketOutputs &outputs);
    ~MumeFallbackSocket() override;

public:
    void disconnectFromHost();
    void connectToHost();
    /// Connects once, accepting only the certificate refused by the previous attempt.
    /// See also canConnectUnverified().
    void connectToHostUnverified();
    /// True if the current server's certificate was refused by the previous attempt,
    /// and the user's settings don't require a verified server.
    NODISCARD bool canConnectUnverified() const;
    /// False if this build has no way to make an encrypted connection.
    NODISCARD static bool supportsEncryption() { return getPreferredSocketType().has_value(); }
    /// Connects once without encryption. See also Configuration's tlsEncryption.
    void connectToHostUnencrypted();
    /// True if the previous attempt failed because the server didn't seem to support
    /// encryption, and the user's settings don't require it.
    NODISCARD bool shouldOfferUnencrypted() const;
    void sendToMud(const TelnetIacBytes &ba);
    NODISCARD bool isConnectedOrConnecting() const;
    /// True if the connection is encrypted and the server has proven its identity.
    NODISCARD bool isVerified() const;

private:
    void noteEncryptionFailure();
    void beginAttempt();
    NODISCARD static std::optional<SocketTypeEnum> getPreferredSocketType();
    NODISCARD static QUrl getWebSocketUrl();
    void startConnecting(SocketTypeEnum type, const QByteArray &acceptedSha256 = {});
    void onCertificateRejected(const RejectedCertificate &cert);
    void onSocketError(const QString &errorString);
    void stopTimer() { m_timer.stop(); }
};

class NODISCARD_QOBJECT MumeSocket : public QObject
{
    Q_OBJECT

protected:
    MumeSocketOutputs &m_outputs;

public:
    explicit MumeSocket(QObject *parent, MumeSocketOutputs &outputs)
        : QObject(parent)
        , m_outputs{outputs}
    {}

private:
    virtual void virt_disconnectFromHost() = 0;
    virtual void virt_connectToHost() = 0;
    virtual void virt_sendToMud(const TelnetIacBytes &) = 0;
    NODISCARD virtual QAbstractSocket::SocketState virt_state() = 0;
    NODISCARD virtual bool virt_isVerified() const = 0;
    NODISCARD virtual bool virt_isStuckInHandshake() const { return false; }
    virtual void virt_onError(QAbstractSocket::SocketError e) = 0;

private:
    virtual void virt_onConnect() { m_outputs.onConnected(); }
    virtual void virt_onDisconnect() { m_outputs.onDisconnected(); }
    virtual void virt_onError2(const QString &errorString);

protected:
    void proxy_log(const QString &msg) { m_outputs.onLog(msg); }
    void onConnect() { virt_onConnect(); }
    void onDisconnect() { virt_onDisconnect(); }
    void onError(QAbstractSocket::SocketError e) { virt_onError(e); }
    void onError2(const QString &errorString) { virt_onError2(errorString); }

public:
    void disconnectFromHost() { virt_disconnectFromHost(); }
    void connectToHost() { virt_connectToHost(); }
    void sendToMud(const TelnetIacBytes &ba) { virt_sendToMud(ba); }
    void sendToMud(const QString &s) { sendToMud(TelnetIacBytes{s.toUtf8()}); }
    NODISCARD QAbstractSocket::SocketState state() { return virt_state(); }
    NODISCARD bool isVerified() const { return virt_isVerified(); }
    /// The server was reached, but the encryption handshake didn't succeed.
    NODISCARD bool isStuckInHandshake() const { return virt_isStuckInHandshake(); }
    NODISCARD bool isConnectedOrConnecting()
    {
        switch (state()) {
        case QAbstractSocket::ConnectingState:
        case QAbstractSocket::ConnectedState:
            return true;
        case QAbstractSocket::UnconnectedState:
        case QAbstractSocket::HostLookupState:
        case QAbstractSocket::BoundState:
        case QAbstractSocket::ListeningState:
        case QAbstractSocket::ClosingState:
            return false;
        default:
            break;
        }
        std::abort();
    }
};

#ifndef Q_OS_WASM
class NODISCARD_QOBJECT MumeSslSocket : public MumeSocket
{
    Q_OBJECT

protected:
    io::buffer<(1 << 13)> m_buffer;
    QSslSocket m_socket;
    const QString m_host;
    const uint16_t m_port;

private:
    /// The user agreed to connect to a server using this unverifiable certificate.
    const QByteArray m_acceptedSha256;
    std::optional<RejectedCertificate> m_rejected;
    bool m_acceptedUnverified = false;
    bool m_handshaking = false;

public:
    explicit MumeSslSocket(QObject *parent,
                           MumeSocketOutputs &outputs,
                           QString host,
                           uint16_t port,
                           QByteArray acceptedSha256 = {});
    ~MumeSslSocket() override;

private:
    void virt_disconnectFromHost() final;
    void virt_connectToHost() override;
    void virt_sendToMud(const TelnetIacBytes &ba) final;
    NODISCARD QAbstractSocket::SocketState virt_state() final;
    NODISCARD bool virt_isVerified() const final;
    NODISCARD bool virt_isStuckInHandshake() const final { return m_handshaking; }
    void virt_onConnect() override;
    void virt_onError(QAbstractSocket::SocketError e) final;

protected slots:
    void slot_onReadyRead();
    void slot_onEncrypted();
    void slot_onSslErrors(const QList<QSslError> &errors);
};

class NODISCARD_QOBJECT MumeTcpSocket final : public MumeSslSocket
{
    Q_OBJECT

public:
    explicit MumeTcpSocket(QObject *parent,
                           MumeSocketOutputs &outputs,
                           const QString &host,
                           const uint16_t port)
        : MumeSslSocket(parent, outputs, host, port)
    {}

private:
    void virt_connectToHost() final;
    void virt_onConnect() final;
};
#endif

class NODISCARD_QOBJECT MumeWebSocket final : public MumeSocket
{
    Q_OBJECT

private:
#ifndef MMAPPER_NO_WEBSOCKET
    QWebSocket m_socket;
#endif
    QTimer m_pingTimer;
    const QUrl m_url;

public:
    explicit MumeWebSocket(QObject *parent, MumeSocketOutputs &outputs, QUrl url);
    ~MumeWebSocket() override;

private:
    void virt_disconnectFromHost() final;
    void virt_connectToHost() override;
    void virt_sendToMud(const TelnetIacBytes &ba) final;
    void virt_onConnect() override;
    NODISCARD QAbstractSocket::SocketState virt_state() override
    {
#ifndef MMAPPER_NO_WEBSOCKET
        return m_socket.state();
#else
        std::abort();
#endif
    }
    // It always uses wss, and never ignores certificate errors.
    NODISCARD bool virt_isVerified() const final
    {
#ifndef MMAPPER_NO_WEBSOCKET
        return m_socket.state() == QAbstractSocket::ConnectedState;
#else
        return false;
#endif
    }
    void virt_onError(QAbstractSocket::SocketError e) final;

protected slots:
    void slot_onBinaryMessageReceived(const QByteArray &);
    void slot_onError(QAbstractSocket::SocketError e) { virt_onError(e); }
#ifndef Q_OS_WASM
    void onSslErrors(const QList<QSslError> &errors);
#endif
};
