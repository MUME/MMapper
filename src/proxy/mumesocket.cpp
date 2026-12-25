// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Ulf Hermann <ulfonk_mennhar@gmx.de> (Alve)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "mumesocket.h"

#include "../configuration/configuration.h"
#include "../global/ConfigConsts-Computed.h"
#include "../global/Consts.h"
#include "../global/io.h"
#include "ServerAddress.h"

#include <tuple>

#include <QByteArray>
#include <QLocale>
#include <QMessageLogContext>
#include <QSslConfiguration>
#include <QString>

static constexpr int PING_MILLIS = 45000;
static constexpr int TIMEOUT_MILLIS = 5000;
static constexpr auto ENCRYPTION_WARNING = "ENCRYPTION WARNING";
static constexpr auto CONNECTION_WARNING = "Warning";

namespace {

bool supportsSsl()
{
#ifdef Q_OS_WASM
    return false;
#else
    return QSslSocket::supportsSsl();
#endif
}

#ifndef Q_OS_WASM
NODISCARD QByteArray getSha256(const QSslCertificate &cert)
{
    return cert.digest(QCryptographicHash::Algorithm::Sha256);
}

NODISCARD QString joinErrors(const QList<QSslError> &errors)
{
    QString msg;
    for (const auto &error : errors) {
        if (!msg.isEmpty()) {
            msg += char_consts::C_SEMICOLON;
            msg += char_consts::C_SPACE;
        }
        msg += error.errorString();
    }
    if (!msg.isEmpty() && !msg.back().isPunct()) {
        msg += char_consts::C_PERIOD;
    }
    return msg;
}
#endif

} // namespace

QString RejectedCertificate::getFingerprint() const
{
    return QString::fromLatin1(sha256.toHex(char_consts::C_COLON)).toUpper();
}

MumeSocketOutputs::~MumeSocketOutputs() = default;

MumeFallbackSocket::MumeFallbackSocket(QObject *parent, MumeSocketOutputs &outputs)
    : QObject(parent)
    , m_timer{this}
    , m_outputs{outputs}
{
    m_timer.setInterval(TIMEOUT_MILLIS);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        assert(m_socket);
        switch (m_socket->state()) {
        case QAbstractSocket::ConnectedState:
            break;
        case QAbstractSocket::HostLookupState:
        case QAbstractSocket::UnconnectedState:
        case QAbstractSocket::ConnectingState:
        case QAbstractSocket::BoundState:
        case QAbstractSocket::ListeningState:
        case QAbstractSocket::ClosingState:
        default:
            noteEncryptionFailure();
            m_socket.reset();
            onSocketError(QStringLiteral("Connection has timed out due to network issues."));
            break;
        }
    });

    struct NODISCARD OutputWrapper final : public MumeSocketOutputs
    {
    private:
        MumeFallbackSocket &m_fallback;
        MumeSocketOutputs &m_outputs;

    public:
        explicit OutputWrapper(MumeFallbackSocket &fallback, MumeSocketOutputs &outputs)
            : m_fallback{fallback}
            , m_outputs{outputs}
        {}

    private:
        void virt_onConnected() final
        {
            m_fallback.stopTimer();
            m_fallback.m_established = true;
            // the fallback was able to encrypt the connection
            m_fallback.m_encryptionFailed = false;
            m_outputs.onConnected();
        }
        void virt_onDisconnected() final { m_outputs.onDisconnected(); }
        void virt_onSocketWarning(const AnsiWarningMessage &msg) final
        {
            m_outputs.onSocketWarning(msg);
        }
        void virt_onSocketError(const QString &errorString) final
        {
            m_fallback.onSocketError(errorString);
        }
        void virt_onSocketStatus(const QString &statusString) final
        {
            m_outputs.onSocketStatus(statusString);
        }
        void virt_onCertificateRejected(const RejectedCertificate &cert) final
        {
            m_fallback.onCertificateRejected(cert);
        }
        void virt_onProcessMudStream(const TelnetIacBytes &buffer) final
        {
            m_outputs.onProcessMudStream(buffer);
        }
        void virt_onLog(const QString &s) final { m_outputs.onLog(s); }
    };
    m_wrapper = std::make_unique<OutputWrapper>(*this, outputs);
}

MumeFallbackSocket::~MumeFallbackSocket()
{
    stopTimer();
    m_socket.reset();
}

void MumeFallbackSocket::disconnectFromHost()
{
    stopTimer();
    if (m_socket && m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->disconnectFromHost();
    }
    m_fallbackPending = false;
}

std::optional<MumeFallbackSocket::SocketTypeEnum> MumeFallbackSocket::getPreferredSocketType()
{
    if (supportsSsl()) {
        return SocketTypeEnum::SSL;
    }
    if (!NO_WEBSOCKET) {
        return SocketTypeEnum::WEBSOCKET;
    }
    return std::nullopt;
}

void MumeFallbackSocket::beginAttempt()
{
    const auto &settings = getConfig().connection;
    m_host = settings.remoteServerName;
    m_port = settings.remotePort;
    m_webSocketUrl = getWebSocketUrl();
    m_unverified = false;
    m_encryptionFailed = false;
}

QUrl MumeFallbackSocket::getWebSocketUrl()
{
    if (NO_WEBSOCKET) {
        return QUrl{};
    }
    const auto &settings = getConfig().connection;
    const QString &host = settings.remoteServerName;
    if (!settings.webSocketUrl.isEmpty()) {
        return parseWebSocketUrl(settings.webSocketUrl);
    }
    if (getPreferredSocketType() == SocketTypeEnum::WEBSOCKET) {
        // It's not a fallback, but the only way to connect.
        return makeWebSocketUrl(host);
    }
    return parseWebSocketUrl(getDefaultWebSocketUrl(host, settings.remotePort));
}

void MumeFallbackSocket::noteEncryptionFailure()
{
    if (m_socket && m_socket->isStuckInHandshake()) {
        m_encryptionFailed = true;
    }
}

bool MumeFallbackSocket::shouldOfferUnencrypted() const
{
    const auto &settings = getConfig().connection;
    return m_encryptionFailed && !settings.tlsEncryption && m_host == settings.remoteServerName
           && m_port == settings.remotePort;
}

void MumeFallbackSocket::connectToHostUnencrypted()
{
    if (CURRENT_PLATFORM == PlatformEnum::Wasm || getConfig().connection.tlsEncryption) {
        assert(false);
        return;
    }
    beginAttempt();
    startConnecting(SocketTypeEnum::INSECURE);
}

void MumeFallbackSocket::connectToHost()
{
    beginAttempt();
    const auto type = getPreferredSocketType();
    if (!type.has_value()) {
        stopTimer();
        m_socket.reset();
        m_encryptionFailed = true;
        m_outputs.onSocketError("This build of MMapper does not support encrypted connections.");
        return;
    }
    startConnecting(type.value());
}

bool MumeFallbackSocket::canConnectUnverified() const
{
    const auto &settings = getConfig().connection;
    return !settings.requireVerified && m_rejected.has_value()
           && m_rejected->host == settings.remoteServerName
           && m_rejected->port == settings.remotePort;
}

void MumeFallbackSocket::connectToHostUnverified()
{
    if (!canConnectUnverified()) {
        assert(false);
        return;
    }
    const QByteArray acceptedSha256 = m_rejected->sha256;
    beginAttempt();
    m_unverified = true;
    startConnecting(SocketTypeEnum::SSL, acceptedSha256);
}

bool MumeFallbackSocket::isVerified() const
{
    return m_socket && m_socket->isVerified();
}

void MumeFallbackSocket::onCertificateRejected(const RejectedCertificate &cert)
{
    stopTimer();
    m_rejected = cert;
    m_outputs.onCertificateRejected(cert);
}

void MumeFallbackSocket::startConnecting(const SocketTypeEnum type, const QByteArray &acceptedSha256)
{
    stopTimer();
    m_state = type;
    m_established = false;
    m_fallbackPending = false;
    // The user's choice only applies to a single attempt.
    m_rejected.reset();
    auto &wrapper = deref(m_wrapper);
    switch (m_state) {
    case SocketTypeEnum::SSL:
#ifndef Q_OS_WASM
        m_socket.reset(new MumeSslSocket(this, wrapper, m_host, m_port, acceptedSha256));
#endif
        break;
    case SocketTypeEnum::WEBSOCKET:
        assert(!NO_WEBSOCKET);
        m_socket.reset(new MumeWebSocket(this, wrapper, m_webSocketUrl));
        break;
    case SocketTypeEnum::INSECURE:
#ifndef Q_OS_WASM
        m_socket.reset(new MumeTcpSocket(this, wrapper, m_host, m_port));
#endif
        break;
    default:
        assert(false);
    }
    // This has to be first, because an error that's reported immediately stops the timer.
    m_timer.start();
    m_socket->connectToHost();
}

void MumeFallbackSocket::sendToMud(const TelnetIacBytes &ba)
{
    assert(m_socket);
    m_socket->sendToMud(ba);
}

void MumeFallbackSocket::onSocketError(const QString &errorString)
{
    // Otherwise the same attempt would later be reported as having timed out, too.
    stopTimer();

    if (m_fallbackPending) {
        return;
    }

    noteEncryptionFailure();

    if (m_established || m_state == SocketTypeEnum::INSECURE
        || CURRENT_PLATFORM == PlatformEnum::Wasm) {
        m_outputs.onSocketError(errorString);
        disconnectFromHost();
        return;
    }

    // The user agreed to connect to one particular server, so that has no fallback.
    if (m_state == SocketTypeEnum::SSL && !m_unverified) {
        if (!m_webSocketUrl.isEmpty()) {
            m_outputs.onSocketWarning(AnsiWarningMessage{AnsiColor16Enum::white,
                                                         AnsiColor16Enum::yellow,
                                                         CONNECTION_WARNING,
                                                         errorString});
            m_outputs.onSocketStatus(
                QString("Attempting using WebSocket at %1 ...").arg(m_webSocketUrl.toString()));
            // This may have been called by the socket that's about to be replaced.
            m_fallbackPending = true;
            QTimer::singleShot(0, this, [this]() {
                if (m_fallbackPending) {
                    startConnecting(SocketTypeEnum::WEBSOCKET);
                }
            });
            return;
        }
    }

    m_outputs.onSocketError("Unable to connect: " + errorString);
}

bool MumeFallbackSocket::isConnectedOrConnecting() const
{
    return m_socket ? m_socket->isConnectedOrConnecting() : false;
}

void MumeSocket::virt_onError2(const QString &errorString)
{
    QString errorStr = errorString;
    if (!errorStr.at(errorStr.length() - 1).isPunct()) {
        errorStr += "!";
    }
    m_outputs.onSocketError(errorStr);
}

#ifndef Q_OS_WASM
MumeSslSocket::MumeSslSocket(QObject *parent,
                             MumeSocketOutputs &outputs,
                             QString host,
                             const uint16_t port,
                             QByteArray acceptedSha256)
    : MumeSocket(parent, outputs)
    , m_socket{this}
    , m_host{std::move(host)}
    , m_port{port}
    , m_acceptedSha256{std::move(acceptedSha256)}
{
    const auto get_ssl_config = [this]() {
        auto config = m_socket.sslConfiguration();
        config.setPeerVerifyMode(QSslSocket::VerifyPeer);
        return config;
    };
    m_socket.setSslConfiguration(get_ssl_config());

    connect(&m_socket, QOverload<>::of(&QAbstractSocket::connected), this, [this]() {
        // On macOS, this is also emitted for a connection that was refused. Qt doesn't try the
        // host's other addresses after that, so the attempt ends with an error or a timeout.
        if (io::isConnected(m_socket.socketDescriptor())) {
            onConnect();
        }
    });
    connect(&m_socket, &QIODevice::readyRead, this, &MumeSslSocket::slot_onReadyRead);
    connect(&m_socket, &QAbstractSocket::disconnected, this, [this]() { onDisconnect(); });
    connect(&m_socket, &QSslSocket::encrypted, this, &MumeSslSocket::slot_onEncrypted);
    connect(&m_socket,
            QOverload<QAbstractSocket::SocketError>::of(&QAbstractSocket::errorOccurred),
            this,
            [this](QAbstractSocket::SocketError e) { this->MumeSslSocket::onError(e); });
    connect(&m_socket,
            QOverload<const QList<QSslError> &>::of(&QSslSocket::sslErrors),
            this,
            &MumeSslSocket::slot_onSslErrors);
}

MumeSslSocket::~MumeSslSocket()
{
    m_socket.abort();
    m_socket.close();
}

void MumeSslSocket::virt_connectToHost()
{
    // REVISIT: Most clients tell the user where they're connecting.
    m_socket.connectToHostEncrypted(m_host, m_port, QIODevice::ReadWrite);
}

void MumeSslSocket::virt_disconnectFromHost()
{
    if (m_socket.state() != QAbstractSocket::UnconnectedState) {
        m_socket.disconnectFromHost();
    }
}

QAbstractSocket::SocketState MumeSslSocket::virt_state()
{
    if (m_socket.state() == QAbstractSocket::ConnectedState && !m_socket.isEncrypted()) {
        return QAbstractSocket::SocketState::ConnectingState;
    }
    return m_socket.state();
}

bool MumeSslSocket::virt_isVerified() const
{
    return m_socket.state() == QAbstractSocket::ConnectedState && m_socket.isEncrypted()
           && !m_acceptedUnverified;
}

void MumeSslSocket::virt_onConnect()
{
    proxy_log("Negotiating handshake with server ...");
    m_handshaking = true;
    m_socket.setSocketOption(QAbstractSocket::LowDelayOption, true);
    m_socket.setSocketOption(QAbstractSocket::KeepAliveOption, true);
    if (io::tuneKeepAlive(m_socket.socketDescriptor())) {
        proxy_log("Tuned TCP keep alive parameters for socket");
    }
}

void MumeSslSocket::virt_onError(QAbstractSocket::SocketError e)
{
    if (e == QAbstractSocket::SocketError::SslHandshakeFailedError && m_rejected.has_value()) {
        m_outputs.onCertificateRejected(m_rejected.value());
        return;
    }

    // MUME disconnecting is not an error. We also handle timeouts separately.
    if (e != QAbstractSocket::SocketError::RemoteHostClosedError
        && e != QAbstractSocket::SocketError::SocketTimeoutError) {
        onError2(m_socket.errorString());
    }
}

void MumeSslSocket::slot_onEncrypted()
{
    m_handshaking = false;
    // This message is misleading; text is buffered until the encryption succeeds.
    proxy_log("Connection now encrypted ...");
    constexpr const bool LOG_CERT_INFO = true;
    if ((LOG_CERT_INFO)) {
        const auto cert = m_socket.peerCertificate();
        const auto commonNameList = cert.subjectInfo(QSslCertificate::CommonName);
        const auto commonName = commonNameList.isEmpty() ? "(n/a)" : commonNameList.front();
        const auto sha256 = QString::fromLatin1(getSha256(cert).toHex(char_consts::C_COLON));
        const auto expStr = QLocale::system().toString(cert.expiryDate(), QLocale::LongFormat);
        proxy_log(QString("Peer certificate common name: %1.").arg(commonName));
        proxy_log(QString("Peer certificate SHA256: %1.").arg(sha256));
        proxy_log(QString("Peer certificate expires: %1.").arg(expStr));
    }

    m_outputs.onConnected();
}

void MumeSslSocket::slot_onSslErrors(const QList<QSslError> &errors)
{
    const QString msg = joinErrors(errors);
    proxy_log("WARNING: " + msg);
    qWarning() << "onSslErrors" << msg;

    const auto cert = m_socket.peerCertificate();
    if (cert.isNull()) {
        // There's nothing the user could accept, so this is reported as an ordinary error.
        return;
    }

    const QByteArray sha256 = getSha256(cert);
    if (!m_acceptedSha256.isEmpty() && sha256 == m_acceptedSha256) {
        m_acceptedUnverified = true;
        m_socket.ignoreSslErrors(errors);
        m_outputs.onSocketWarning(
            AnsiWarningMessage{AnsiColor16Enum::WHITE,
                               AnsiColor16Enum::red,
                               ENCRYPTION_WARNING,
                               "This server's identity is not verified! Someone may be"
                               " intercepting your connection. "
                                   + msg});
        return;
    }

    // Not ignoring the errors causes the handshake to fail; see virt_onError().
    m_rejected = RejectedCertificate{m_host,
                                     m_port,
                                     msg,
                                     QLocale::system().toString(cert.expiryDate(),
                                                                QLocale::LongFormat),
                                     sha256};
}

void MumeSslSocket::slot_onReadyRead()
{
    // REVISIT: check return value?
    std::ignore = io::readAllAvailable(m_socket, m_buffer, [this](const QByteArray &byteArray) {
        assert(!byteArray.isEmpty());
        m_outputs.onProcessMudStream(TelnetIacBytes{byteArray});
    });
}

void MumeSslSocket::virt_sendToMud(const TelnetIacBytes &ba)
{
    if (!isConnectedOrConnecting()) {
        qWarning() << "Socket is not connected";
        return;
    }
    m_socket.write(ba.getQByteArray());
}

void MumeTcpSocket::virt_connectToHost()
{
    m_socket.connectToHost(m_host, m_port);
}

void MumeTcpSocket::virt_onConnect()
{
    // Warn user of the insecure connection
    QString msg = "This connection is not encrypted! Others can read everything you send and"
                  " receive, including your password.";
    if (!supportsSsl() && NO_WEBSOCKET) {
        msg += " Recompile MMapper with OpenSSL or WebSocket support to avoid this.";
    }
    m_outputs.onSocketWarning(
        AnsiWarningMessage{AnsiColor16Enum::WHITE, AnsiColor16Enum::red, ENCRYPTION_WARNING, msg});

    m_socket.setSocketOption(QAbstractSocket::LowDelayOption, true);
    m_socket.setSocketOption(QAbstractSocket::KeepAliveOption, true);
    if (io::tuneKeepAlive(m_socket.socketDescriptor())) {
        proxy_log("Tuned TCP keep alive parameters for socket");
    }

    m_outputs.onConnected();
}
#endif

MumeWebSocket::MumeWebSocket(QObject *parent, MumeSocketOutputs &outputs, QUrl url)
    : MumeSocket(parent, outputs)
#ifndef MMAPPER_NO_WEBSOCKET
    , m_socket{QLatin1String(""), QWebSocketProtocol::VersionLatest, this}
#endif
    , m_url{std::move(url)}
{
#ifndef MMAPPER_NO_WEBSOCKET
    connect(&m_socket,
            &QWebSocket::binaryMessageReceived,
            this,
            &MumeWebSocket::slot_onBinaryMessageReceived);
    connect(&m_socket, &QWebSocket::disconnected, this, [this]() { onDisconnect(); });
    connect(&m_socket, &QWebSocket::connected, this, [this]() { onConnect(); });
    connect(&m_socket,
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
            &QWebSocket::errorOccurred,
#else
            QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::error),
#endif
            this,
            [this](QAbstractSocket::SocketError e) { onError(e); });
#ifndef Q_OS_WASM
    connect(&m_socket,
            QOverload<const QList<QSslError> &>::of(&QWebSocket::sslErrors),
            this,
            &MumeWebSocket::onSslErrors);
#endif
    connect(&m_pingTimer, &QTimer::timeout, &m_socket, [this]() { m_socket.ping(); });
#endif

    // Periodically ping to avoid proxies killing the connection
    m_pingTimer.setInterval(PING_MILLIS);
}

MumeWebSocket::~MumeWebSocket()
{
#ifndef MMAPPER_NO_WEBSOCKET
    m_socket.close();
#endif
    m_pingTimer.stop();
}

void MumeWebSocket::virt_connectToHost()
{
#ifndef MMAPPER_NO_WEBSOCKET
    QNetworkRequest req(m_url);
    req.setRawHeader("Sec-WebSocket-Protocol", "binary");
    m_socket.open(req);
#endif
}

void MumeWebSocket::virt_onConnect()
{
    m_pingTimer.start();

    m_outputs.onConnected();
}

void MumeWebSocket::virt_disconnectFromHost()
{
#ifndef MMAPPER_NO_WEBSOCKET
    m_socket.close();
#endif
    m_pingTimer.stop();
}

void MumeWebSocket::slot_onBinaryMessageReceived(const QByteArray &byteArray)
{
    m_outputs.onProcessMudStream(TelnetIacBytes{byteArray});
    m_pingTimer.start();
}

void MumeWebSocket::virt_sendToMud(const TelnetIacBytes &ba)
{
    if (!isConnectedOrConnecting()) {
        qWarning() << "Socket is not connected";
        return;
    }
#ifndef MMAPPER_NO_WEBSOCKET
    m_socket.sendBinaryMessage(ba.getQByteArray());
#else
    std::ignore = ba;
#endif
    m_pingTimer.start();
}

void MumeWebSocket::virt_onError(QAbstractSocket::SocketError e)
{
    // MUME disconnecting is not an error. We also handle timeouts separately.
    if (e != QAbstractSocket::SocketError::RemoteHostClosedError
        && e != QAbstractSocket::SocketError::SocketTimeoutError) {
#ifndef MMAPPER_NO_WEBSOCKET
        onError2(m_socket.errorString());
#endif
        m_pingTimer.stop();
    }
}

#ifndef Q_OS_WASM
void MumeWebSocket::onSslErrors(const QList<QSslError> &errors)
{
    const QString msg = joinErrors(errors);
    proxy_log("WARNING: " + msg);
#ifndef MMAPPER_NO_WEBSOCKET
    qWarning() << "onSslErrors" << m_socket.errorString() << msg;
#endif

    m_outputs.onSocketWarning(
        AnsiWarningMessage{AnsiColor16Enum::WHITE, AnsiColor16Enum::red, ENCRYPTION_WARNING, msg});
}
#endif
