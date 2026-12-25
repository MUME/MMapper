// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Ulf Hermann <ulfonk_mennhar@gmx.de> (Alve)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "proxy.h"

#include "../client/HotkeyManager.h"
#include "../clock/mumeclock.h"
#include "../configuration/PasswordConfig.h"
#include "../configuration/configuration.h"
#include "../display/mapcanvas.h"
#include "../display/prespammedpath.h"
#include "../global/LineUtils.h"
#include "../global/MakeQPointer.h"
#include "../global/SendToUser.h"
#include "../global/Version.h"
#include "../global/io.h"
#include "../group/mmapper2group.h"
#include "../map/parseevent.h"
#include "../mpi/remoteedit.h"
#include "../observer/gameobserver.h"
#include "../parser/abstractparser.h"
#include "../parser/mumexmlparser.h"
#include "../pathmachine/mmapper2pathmachine.h"
#include "../roompanel/RoomManager.h"
#include "AbstractSocket.h"
#include "MudTelnet.h"
#include "ServerAddress.h"
#include "UserTelnet.h"
#include "connectionlistener.h"
#include "mumesocket.h"
#include "telnetfilter.h"

#include <cassert>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <QByteArray>
#include <QMessageLogContext>
#include <QObject>
#include <QScopedPointer>
#include <QSslSocket>
#include <QTcpSocket>

using mmqt::makeQPointer;

namespace { // anonymous

// If this is true, then "Error: xxx", "Hint: xxx", or "Status: xxx" is shown
// otherwise if false, then just only "xxx" is shown.
const volatile bool g_prefixMessagesToUser = true;
const volatile bool g_showVersionInWelcomeMessage = IS_DEBUG_BUILD;
//
constexpr const auto whiteOnCyan = getRawAnsi(AnsiColor16Enum::white, AnsiColor16Enum::cyan);

constexpr const std::string_view REQUIRE_VERIFIED_HINT
    = "To allow this at your own risk, disable \"Require verified server\" under Advanced Connection in MMapper's preferences.";

constexpr const std::string_view REQUIRE_ENCRYPTION_HINT
    = "To allow this at your own risk, disable \"Require encryption\" under Advanced Connection in MMapper's preferences.";

NODISCARD ProxyHost &getProxyHost(ConnectionListener &listener)
{
    // dynamic cast can fail
    auto *const host = dynamic_cast<ProxyHost *>(listener.parent());
    if (host == nullptr) {
        throw std::runtime_error("ConnectionListener's parent must implement ProxyHost");
    }
    return *host;
}

} // namespace

struct NODISCARD Proxy::UserSocketOutputs
{
public:
    virtual ~UserSocketOutputs();

public:
    void onDisconnected() { virt_onDisconnected(); }
    void onReadyRead() { virt_onReadyRead(); }

private:
    virtual void virt_onDisconnected() = 0;
    virtual void virt_onReadyRead() = 0;
};

Proxy::UserSocketOutputs::~UserSocketOutputs() = default;

using AbstractSocketGetter = std::function<AbstractSocket *()>;

class NODISCARD Proxy::UserSocket final : public QObject
{
private:
    // Indirect getter so getSocket() re-evaluates m_userSocket on every call, allowing
    // disconnectFromHost/sendToSocket to handle a null socket gracefully after teardown.
    AbstractSocketGetter m_get_socket;
    Proxy::UserSocketOutputs &m_outputs;

public:
    explicit UserSocket(AbstractSocketGetter get_socket, QObject *parent, UserSocketOutputs &outputs)
        : QObject(parent)
        , m_get_socket{std::move(get_socket)}
        , m_outputs{outputs}
    {
        QObject::connect(getSocket(), &AbstractSocket::sig_disconnected, this, [this]() {
            m_outputs.onDisconnected();
        });
        QObject::connect(getSocket(), &QIODevice::readyRead, this, [this]() {
            m_outputs.onReadyRead();
        });
    }
    ~UserSocket() final;

private:
    NODISCARD AbstractSocket *getSocket() { return m_get_socket(); }

public:
    void disconnectFromHost()
    {
        auto *const pSocket = getSocket();
        if (pSocket == nullptr) {
            qWarning() << "tried to disconnect from a non-existent user socket";
            return;
        }
        auto &socket = deref(pSocket);
        socket.flush();
        socket.disconnectFromHost();
    }
    void sendToSocket(const TelnetIacBytes &bytes)
    {
        auto *const pSocket = getSocket();
        if (pSocket == nullptr) {
            qWarning() << "tried to send bytes to non-existent user socket";
            return;
        }
        auto &socket = deref(pSocket);
        if (!socket.isConnected()) {
            qWarning() << "tried to send bytes to closed user socket";
            return;
        }
        socket.write(bytes.getQByteArray());
    }
};

Proxy::UserSocket::~UserSocket()
{
    disconnectFromHost();
}

QPointer<Proxy> Proxy::allocInit(MapData &md,
                                 Mmapper2PathMachine &pm,
                                 PrespammedPath &pp,
                                 Mmapper2Group &gm,
                                 RemoteEdit &re,
                                 MumeClock &mc,
                                 CTimers &ct,
                                 MapCanvas &mca,
                                 GameObserver &go,
                                 std::unique_ptr<AbstractSocket> userSocket,
                                 ConnectionListener &listener)
{
    auto proxy = makeQPointer<Proxy>(
        Badge<Proxy>{}, md, pm, pp, gm, re, mc, ct, mca, go, std::move(userSocket), listener);
    deref(proxy).init();
    return proxy;
}

Proxy::Proxy(Badge<Proxy>,
             MapData &md,
             Mmapper2PathMachine &pm,
             PrespammedPath &pp,
             Mmapper2Group &gm,
             RemoteEdit &re,
             MumeClock &mc,
             CTimers &ct,
             MapCanvas &mca,
             GameObserver &go,
             std::unique_ptr<AbstractSocket> userSocket,
             ConnectionListener &listener)
    : QObject(&listener)
    , m_mapData(md)
    , m_pathMachine(pm)
    , m_prespammedPath(pp)
    , m_groupManager(gm)
    , m_remoteEdit(re)
    , m_mumeClock(mc)
    , m_timers(ct)
    , m_mapCanvas(mca)
    , m_gameObserver(go)
    , m_host{::getProxyHost(listener)}
    , m_userSocket{std::move(userSocket)}
{
    //
}

Proxy::~Proxy()
{
    // This can happen as a result of the user hitting Alt-F4 to close the MMapper window.
    sendNewlineToUser();
    sendStatusToUser("MMapper proxy is shutting down.");

    {
        qDebug() << "disconnecting mud socket...";
        getMudSocket().disconnectFromHost();
    }

    {
        qDebug() << "disconnecting user socket...";
        getUserSocket().disconnectFromHost();
    }

    getGameObserver().observeDisconnected();

    destroyPipelineObjects();
}

void Proxy::destroyPipelineObjects()
{
    qDebug() << "disconnecting proxy";
    getPipeline().apis.sendToUserLifetime.reset();
    getPipeline().mud.mudSocket.reset();
    getPipeline().user.userSocket.reset();
    m_pipeline.reset();
}

void Proxy::allocPipelineObjects()
{
    if (m_pipeline != nullptr) {
        std::abort();
    }

    m_pipeline = std::make_unique<Pipeline>();

    // Two main paths:
    // UserSocket -> UserTelnet -> UserTelnetFilter -> (User)Parser
    // MudSocket -> MudTelnet -> MudTelnetFilter -> (Mud)Parser
    //
    // TODO: refactor the Parser into UserParser and MudParser.
    // The distinction is already partly in place for AbstractParser (User)
    //   vs the XmlParser (Mud) which is being converted from Xml to Gmcp.

    allocUserSocket();
    allocMudSocket();

    allocUserTelnet();
    allocMudTelnet();

    allocParser();

    auto &lifetime = getPipeline().apis.sendToUserLifetime.emplace();
    global::registerSendToUser(lifetime, [this](const QString &str) {
        //
        sendToUser(SendToUserSourceEnum::FromMMapper, str);
        sendPromptToUser();
    });
}

void Proxy::allocUserSocket()
{
    // The only reason this class exist is for symmetry with the other output interfaces;
    // the Proxy::UserSocket class could just call these directly without using a virtual interface.
    struct NODISCARD LocalUserSocketOutputs final : public UserSocketOutputs
    {
    private:
        Proxy &m_proxy;

    public:
        explicit LocalUserSocketOutputs(Proxy &proxy)
            : m_proxy{proxy}
        {}

    private:
        NODISCARD Proxy &getProxy() { return m_proxy; }

    private:
        void virt_onDisconnected() final
        {
            qDebug() << "user socket disconnected";
            getProxy().userTerminatedConnection();
        }
        void virt_onReadyRead() final { getProxy().processUserStream(); }
    };

    auto &pipe = getPipeline();
    auto &out = pipe.outputs.user.userSocketOutputs = std::make_unique<LocalUserSocketOutputs>(
        *this);
    pipe.user.userSocket
        = std::make_unique<UserSocket>([this]() -> AbstractSocket * { return m_userSocket.get(); },
                                       this,
                                       deref(out));
}

void Proxy::allocMudSocket()
{
    struct NODISCARD LocalMumeSocketOutputs final : public MumeSocketOutputs
    {
    private:
        Proxy &m_proxy;

    public:
        explicit LocalMumeSocketOutputs(Proxy &proxy)
            : m_proxy{proxy}
        {}

    private:
        NODISCARD Proxy &getProxy() { return m_proxy; }
        NODISCARD MudTelnet &getMudTelnet() { return getProxy().getMudTelnet(); }
        NODISCARD MumeXmlParser &getMudParser() { return getProxy().getMudParser(); }
        NODISCARD UserTelnet &getUserTelnet() { return getProxy().getUserTelnet(); }
        NODISCARD Mmapper2Group &getGroupManager() { return getProxy().getGroupManager(); }
        NODISCARD ProxyHost &getHost() { return getProxy().getHost(); }
        NODISCARD GameObserver &getGameObserver() { return getProxy().getGameObserver(); }

    private:
        void virt_onConnected() final
        {
            qDebug() << "mud socket connected";
            // It's a historical accident that GameObserver is first. It should probably be last.
            getGameObserver().observeConnected();
            getUserTelnet().onConnected();
            getProxy().onMudConnected();
        }

        void virt_onSocketWarning(const AnsiWarningMessage &warning) final
        {
            getProxy().sendWarningToUser(warning);
        }

        void virt_onSocketError(const QString &msg) final
        {
            getMudParser().onReset();
            getGroupManager().onReset();
            getProxy().onMudError(msg);
        }

        void virt_onSocketStatus(const QString &msg) final
        {
            getProxy().sendStatusToUser(msg.toUtf8().toStdString());
        }

        void virt_onCertificateRejected(const RejectedCertificate &cert) final
        {
            getMudParser().onReset();
            getGroupManager().onReset();
            getProxy().onCertificateRejected(cert);
        }

        void virt_onDisconnected() final
        {
            qDebug() << "mud socket disconnected";
            getMudTelnet().onDisconnected();
            getMudParser().onReset();
            getGroupManager().onReset();
            getProxy().mudTerminatedConnection();
        }

        void virt_onProcessMudStream(const TelnetIacBytes &bytes) final
        {
            getMudTelnet().onAnalyzeMudStream(bytes);
        }

        void virt_onLog(const QString &msg) final
        {
            // Historically this has said "Proxy", even though it's from the MudSocket;
            // if we're going to do that, then we might as well just call getProxy().log().
            if ((false)) {
                getProxy().log(msg);
            } else {
                getHost().log("Proxy", msg);
            }
        }
    };

    auto &pipe = getPipeline();
    auto &out = pipe.outputs.mud.mudSocketOutputs = std::make_unique<LocalMumeSocketOutputs>(*this);
    auto &outputs = deref(out);
    pipe.mud.mudSocket = std::make_unique<MumeFallbackSocket>(this, outputs);
}

void Proxy::allocUserTelnet()
{
    struct NODISCARD LocalUserTelnetOutputs final : public UserTelnetOutputs
    {
    private:
        Proxy &m_proxy;

    public:
        explicit LocalUserTelnetOutputs(Proxy &proxy)
            : m_proxy{proxy}
        {}

    private:
        NODISCARD Proxy &getProxy() { return m_proxy; }
        NODISCARD MudTelnet &getMudTelnet() { return getProxy().getMudTelnet(); }
        NODISCARD TelnetLineFilter &getUserTelnetFilter()
        {
            return getProxy().getUserTelnetFilter();
        }
        NODISCARD UserSocket &getUserSocket() { return getProxy().getUserSocket(); }

    private:
        void virt_onAnalyzeUserStream(const RawBytes &rawBytes, const bool goAhead) final
        {
            // inbound (from user)
            getUserTelnetFilter().receive(rawBytes, goAhead);
        }

        void virt_onSendToSocket(const TelnetIacBytes &bytes) final
        {
            // outbound (to user)
            getUserSocket().sendToSocket(bytes);
        }
        void virt_onRelayGmcpFromUserToMud(const GmcpMessage &gmcp) final
        {
            // forwarded (to mud)
            getMudTelnet().onGmcpToMud(gmcp);
        }

        void virt_onRelayNawsFromUserToMud(int w, int h) final
        {
            // forwarded (to mud)
            getMudTelnet().onRelayNaws(w, h);
        }
        void virt_onRelayTermTypeFromUserToMud(const TelnetTermTypeBytes &bytes) final
        {
            // forwarded (to mud)
            getMudTelnet().onRelayTermType(bytes);
        }
        void virt_onRelayNewEnvironFromUserToMud(const TelnetNewEnvironBytes &bytes) final
        {
            // forwarded (to mud)
            getMudTelnet().onRelayNewEnviron(bytes);
        }
    };

    auto &pipe = getPipeline();
    auto &out = pipe.outputs.user.userTelnetOutputs = std::make_unique<LocalUserTelnetOutputs>(
        *this);
    pipe.user.userTelnet = std::make_unique<UserTelnet>(deref(out));

    // Telnet -> LineFilter -> Parser
    //
    // note: backspaces are not processed here, because the line filter is really just a buffer
    // so entire user commands are sent at once to the parser. Handling backspaces requires
    // knowledge of the position within the line, so they're processed in the parser.
    pipe.user.userTelnetFilter
        = std::make_unique<TelnetLineFilter>(TelnetLineFilter::OptionBackspacesEnum::No,
                                             [this](const TelnetData &data) {
                                                 getUserParser().slot_parseNewUserInput(data);
                                             });
}

void Proxy::allocMudTelnet()
{
    struct NODISCARD LocalMudTelnetOutputs final : public MudTelnetOutputs
    {
    private:
        Proxy &m_proxy;

    public:
        explicit LocalMudTelnetOutputs(Proxy &proxy)
            : m_proxy{proxy}
        {}

    private:
        NODISCARD Proxy &getProxy() { return m_proxy; }
        NODISCARD TelnetLineFilter &getMudTelnetFilter() { return getProxy().getMudTelnetFilter(); }
        NODISCARD UserTelnet &getUserTelnet() { return getProxy().getUserTelnet(); }
        NODISCARD MumeXmlParser &getMudParser() { return getProxy().getMudParser(); }
        NODISCARD Mmapper2Group &getGroupManager() { return getProxy().getGroupManager(); }
        NODISCARD MumeClock &getMumeClock() { return getProxy().getMumeClock(); }
        NODISCARD GameObserver &getGameObserver() { return getProxy().getGameObserver(); }

    private:
        void virt_onAnalyzeMudStream(const RawBytes &bytes, bool goAhead) final
        {
            // inbound (from mud)
            getMudTelnetFilter().receive(bytes, goAhead);
        }

        void virt_onSendToSocket(const TelnetIacBytes &bytes) final
        {
            // outbound (to mud)
            getProxy().onSendToMudSocket(bytes);
        }

        void virt_onRelayEchoMode(const bool echo) final
        {
            // forwarded (to user)
            getUserTelnet().onRelayEchoMode(echo);

            // observers
            getGameObserver().observeToggledEchoMode(echo);
        }

        void virt_onRelayGmcpFromMudToUser(const GmcpMessage &msg) final
        {
            const bool isMumeClient = msg.isMumeClientView() || msg.isMumeClientEdit()
                                      || msg.isMumeClientCancelEdit() || msg.isMumeClientError()
                                      || msg.isMumeClientWrite() || msg.isMumeClientXml();

            if (!isMumeClient) {
                // forwarded (to user)
                getUserTelnet().onGmcpToUser(msg);
            }

            // REVISIT: should parser be first?
            getGroupManager().slot_parseGmcpInput(msg);
            getMudParser().slot_parseGmcpInput(msg);
            getGameObserver().observeSentToUserGmcp(msg);
        }

        void virt_onSendGameTimeToClock(const MsspTime &msspTime) final
        {
            // special parsing of game time (from mud)
            getMumeClock().parseMSSP(msspTime);
        }

        void virt_onSendMSSPToUser(const TelnetMsspBytes &bytes) final
        {
            // forwarded (to user)
            getUserTelnet().onSendMSSPToUser(bytes);
        }

        void virt_onRelayNewEnvironFromMudToUser(const TelnetNewEnvironBytes &bytes) final
        {
            // forwarded (to user)
            getUserTelnet().onRelayNewEnvironRequest(bytes);
        }

        void virt_onTryCharLogin() final
        {
            const auto &account = getConfig().account;
            if (account.rememberLogin && !account.accountName.isEmpty() && account.accountPassword) {
                if (!getProxy().getMudSocket().isVerified()) {
                    getProxy().sendStatusToUser(
                        "Auto-login was skipped because the connection is not secure.");
                    return;
                }
                // fetch asynchronously from keychain
                getProxy().m_autoLoginAccount = account.accountName;
                getProxy().getPasswordConfig().getPassword();
            }
        }

        void virt_onMumeClientError(const QString &errmsg) final
        {
            qInfo() << errmsg;
            getProxy().sendToUser(SendToUserSourceEnum::FromMMapper,
                                  QString("MUME.Client protocol error: %1").arg(errmsg));
        }
    };

    auto &pipe = getPipeline();
    auto &out = pipe.outputs.mud.mudTelnetOutputs = std::make_unique<LocalMudTelnetOutputs>(*this);
    pipe.mud.mudTelnet = std::make_unique<MudTelnet>(deref(out));

    // Telnet -> LineFilter -> Parser
    //
    // note: backspaces are processed here for "twiddlers" displayed as 1-letter prompts
    // overwritten by backspace to simulate a rotating bar.
    pipe.mud.mudTelnetFilter
        = std::make_unique<TelnetLineFilter>(TelnetLineFilter::OptionBackspacesEnum::Yes,
                                             [this](const TelnetData &data) {
                                                 getMudParser().slot_parseNewMudInput(data);
                                             });
}

void Proxy::allocParser()
{
    struct NODISCARD LocalParserOutputs final : public AbstractParserOutputs
    {
    private:
        Proxy &m_proxy;
        QString m_lastPrompt;
        bool m_wasCompact = false;
        bool m_wasPrompt = false;
        size_t m_newlines = 0;

    public:
        explicit LocalParserOutputs(Proxy &proxy)
            : m_proxy{proxy}
        {}

    private:
        NODISCARD Proxy &getProxy() { return m_proxy; }
        NODISCARD MudTelnet &getMudTelnet() { return getProxy().getMudTelnet(); }
        NODISCARD UserTelnet &getUserTelnet() { return getProxy().getUserTelnet(); }
        NODISCARD GameObserver &getGameObserver() { return getProxy().getGameObserver(); }
        NODISCARD ProxyHost &getHost() { return getProxy().getHost(); }
        NODISCARD MapCanvas &getMapCanvas() { return getProxy().getMapCanvas(); }
        NODISCARD Mmapper2PathMachine &getPathMachine() { return getProxy().getPathMachine(); }
        NODISCARD PrespammedPath &getPrespam() { return getProxy().getPrespam(); }

    private:
        void virt_onSendToMud(const QString &s) final
        {
            m_wasPrompt = false;
            getMudTelnet().onSendToMud(s);

            if (getMudTelnet().getEchoMode()) {
                getGameObserver().observeSentToMud(s);
            }
        }

        // FIXME: This function is way too complicated, and the special newline/prompt handling
        // may also need to be done at a different point in the pipeline.
        void virt_onSendToUser(const SendToUserSourceEnum source,
                               const QString &s,
                               const bool goAhead) final
        {
            bool isTwiddler = false;
            bool isPrompt = false;

            switch (source) {
            case SendToUserSourceEnum::NoLongerPrompted:
                assert(s.isEmpty());
                m_wasPrompt = false;
                return;
            case SendToUserSourceEnum::DuplicatePrompt:
            case SendToUserSourceEnum::SimulatedPrompt:
                isPrompt = true;
                break;
            case SendToUserSourceEnum::FromMud:
                if (s.isEmpty()) {
                    break;
                }
                isTwiddler = s.back() == char_consts::C_BACKSPACE;
                isPrompt = s.back() != char_consts::C_NEWLINE && !isTwiddler;
                if (isPrompt) {
                    m_wasCompact = (m_newlines == 1);
                }
                break;
            case SendToUserSourceEnum::SimulatedOutput:
            case SendToUserSourceEnum::FromMMapper:
                break;
            }

            if (!goAhead && s.isEmpty()) {
                return;
            }

            if (isPrompt && m_wasPrompt && m_lastPrompt == s) {
                return;
            }

            MAYBE_UNUSED const bool endsInNewline = s.back() == char_consts::C_NEWLINE;
            assert(goAhead == (isPrompt || isTwiddler));
            assert(goAhead == !endsInNewline);

            auto startsWithNewline = [](QStringView sv) {
                if (sv.isEmpty()) {
                    return false;
                }
                if (sv.front() == char_consts::C_CARRIAGE_RETURN) {
                    sv = sv.mid(1);
                }
                return !sv.empty() && sv.front() == char_consts::C_NEWLINE;
            };

            // A prompt that starts with CR or BS overwrites the previous one, and one that ends
            // with CR or BS is overwritten by the next prompt; after a CR, by any text, as in a
            // terminal. Text that starts by erasing the rest of the prompt's line (ESC [ K), as
            // MUME does after a prompt it redraws, also goes on it. Telnet sends a bare CR as
            // CR NUL.
            auto isOverwrite = [](const QChar c) {
                return c == char_consts::C_CARRIAGE_RETURN || c == char_consts::C_BACKSPACE;
            };
            auto startsWithEraseLine = [](QStringView sv) {
                return sv.startsWith(u"\x1b[K") || sv.startsWith(u"\x1b[0K");
            };
            auto withoutTrailingNul = [](QStringView sv) {
                while (!sv.empty() && sv.back() == char_consts::C_NUL) {
                    sv.chop(1);
                }
                return sv;
            };
            const QStringView lastPromptEnd = withoutTrailingNul(m_lastPrompt);
            const bool overwritesPrompt
                = m_wasPrompt
                  && ((!s.isEmpty() && isOverwrite(s.front()) && !startsWithNewline(s))
                      || startsWithEraseLine(s)
                      || (!lastPromptEnd.empty()
                          && (lastPromptEnd.back() == char_consts::C_CARRIAGE_RETURN
                              || (isPrompt && isOverwrite(lastPromptEnd.back())))));

            // The logic for isMissingNewline may be incomplete; expect more bugs here.
            const bool isMissingNewline
                = m_wasPrompt ? (!isTwiddler && !overwritesPrompt && !startsWithNewline(s))
                              : (isPrompt && (m_wasCompact ? m_newlines == 0 : m_newlines < 2));
            if (isMissingNewline) {
                // add the missing newline.
                getUserTelnet().onSendToUser(string_consts::S_NEWLINE, false);
            }
            getUserTelnet().onSendToUser(s, goAhead);

            // FIXME: This is probably in the wrong location; the game observer should only
            // receive messages originating from the Mud; however in this location it also
            // receives some (but possibly not all) messages originating from MMapper's
            // command parser.
            getGameObserver().observeSentToUser(s);

            switch (source) {
            case SendToUserSourceEnum::FromMud:
            case SendToUserSourceEnum::DuplicatePrompt:
            case SendToUserSourceEnum::SimulatedPrompt:
            case SendToUserSourceEnum::SimulatedOutput:
            case SendToUserSourceEnum::FromMMapper:
            case SendToUserSourceEnum::NoLongerPrompted:
                break;
            }

            m_wasPrompt = isPrompt || isTwiddler;
            if (m_wasPrompt) {
                m_lastPrompt = s;
            } else {
                mmqt::foreachLine(s, [this](QStringView sv, bool hasNewline) {
                    if (!hasNewline) {
                        m_newlines = 0;
                        return;
                    }
                    if (!sv.empty() && sv.back() == char_consts::C_CARRIAGE_RETURN) {
                        sv.chop(1);
                    }
                    if (sv.isEmpty()) {
                        ++m_newlines;
                    } else {
                        m_newlines = 1;
                    }
                });
            }
        }

        void virt_onHandleParseEvent(const SigParseEvent &sigParseEvent) final
        {
            getPathMachine().slot_handleParseEvent(sigParseEvent);
        }

        void virt_onReleaseAllPaths() final { getPathMachine().slot_releaseAllPaths(); }
        void virt_onShowPath(const CommandQueue &path) final { getPrespam().slot_setPath(path); }
        void virt_onMapChanged() final { getMapCanvas().slot_mapChanged(); }
        void virt_onGraphicsSettingsChanged() final { getMapCanvas().graphicsSettingsChanged(); }
        void virt_onLog(const QString &mod, const QString &msg) final { getHost().log(mod, msg); }
        void virt_onNewRoomSelection(const SigRoomSelection &sel) final
        {
            getMapCanvas().slot_setRoomSelection(sel);
        }

        // (via user command)
        void virt_onSetMode(const MapModeEnum mode) final { getHost().setMode(mode); }
    };

    auto &pipe = getPipeline();
    auto &conn = pipe.apis.proxyMudConnection = std::make_unique<ProxyMudConnectionApi>(*this);
    auto &gmcp = pipe.apis.proxyGmcp = std::make_unique<ProxyUserGmcpApi>(*this);
    auto &out = pipe.outputs.parserXmlOutputs = std::make_unique<LocalParserOutputs>(*this);

    auto &parserCommon = pipe.common.parserCommonData;
    parserCommon = std::make_unique<ParserCommonData>(m_timers);

    /* this duplication is ridiculous, but it's painful to tease these two apart
     * because compiling takes so long. */
    pipe.mud.mudParser = std::make_unique<MumeXmlParser>(m_mapData,
                                                         m_mumeClock,
                                                         deref(conn),
                                                         deref(gmcp),
                                                         m_groupManager.getGroupManagerApi(),
                                                         m_gameObserver,
                                                         m_host.getHotkeyManager(),
                                                         this,
                                                         deref(out),
                                                         deref(parserCommon));
    pipe.user.userParser = std::make_unique<AbstractParser>(m_mapData,
                                                            m_mumeClock,
                                                            deref(conn),
                                                            deref(gmcp),
                                                            m_groupManager.getGroupManagerApi(),
                                                            m_host.getHotkeyManager(),
                                                            this,
                                                            deref(out),
                                                            deref(parserCommon),
                                                            m_gameObserver,
                                                            m_remoteEdit.getApi());

    /* The login credentials are fetched asynchronously because the OS will prompt the user for permission */
    pipe.mud.passwordConfig = std::make_unique<PasswordConfig>(this);
    QObject::connect(pipe.mud.passwordConfig.get(),
                     &PasswordConfig::sig_error,
                     this,
                     [](const QString &err) { qWarning() << err; });

    QObject::connect(pipe.mud.passwordConfig.get(),
                     &PasswordConfig::sig_incomingPassword,
                     this,
                     [this](const QString &password) {
                         // The connection or the account may have changed while waiting for the
                         // keychain, in which case the password must not be sent.
                         const auto name = std::exchange(m_autoLoginAccount, std::nullopt);
                         const auto &account = getConfig().account;
                         if (!name.has_value() || name != account.accountName
                             || !account.rememberLogin || !isConnected()
                             || !getMudSocket().isVerified()) {
                             return;
                         }
                         getMudTelnet().onLoginCredentials(name.value(), password);
                     });
}

void Proxy::init()
{
    auto initMisc = [this]() {
        // TODO: convert these from Qt signals
        QObject::connect(&m_mapData, &MapData::sig_onForcedPositionChange, this, [this]() {
            getMudParser().onForcedPositionChange();
        });
        // Edits and cancellations made in the remote editor go to MUME over GMCP.
        QObject::connect(&m_remoteEdit,
                         &RemoteEdit::sig_sendGmcp,
                         this,
                         [this](const GmcpMessage &msg) {
                             getMudTelnet().onSubmitGmcpMumeClient(msg);
                         });
    };

    allocPipelineObjects();

    initMisc();

    log("Connection to client established ...");
    sendWelcomeToUser();
    sendSyntaxHintToUser("Type", "help", "for help.");

    connectToMud();
}

void Proxy::gmcpToMud(const GmcpMessage &msg)
{
    getMudTelnet().onGmcpToMud(msg);
}
void Proxy::gmcpToUser(const GmcpMessage &msg)
{
    getUserTelnet().onGmcpToUser(msg);
}

void Proxy::sendToMud(const QString &s)
{
    // REVISIT: this bypasses game observer, but it also appears to be unused.
    getMudTelnet().onSendToMud(s);
}

void Proxy::sendToUser(const SendToUserSourceEnum source, const QString &s)
{
    // FIXME: this is layered incorrectly
    getUserParser().sendToUser(source, s);
}

void Proxy::onMudConnected()
{
    m_serverState = ServerStateEnum::Connected;

    log("Connection to server established ...");

    // Reset clock precision to its lowest level
    m_mumeClock.setPrecision(MumeClockPrecisionEnum::UNSET);
}

void Proxy::onMudError(const QString &errorStr)
{
    m_serverState = ServerStateEnum::Error;

    qWarning() << "Mud socket error" << errorStr;
    log(errorStr);

    sendNewlineToUser();
    sendErrorToUser(mmqt::toStdStringUtf8(errorStr));

    // This never terminates the user's connection, because the user has to be able to respond.
    const bool offer = getMudSocket().shouldOfferUnencrypted();
    const bool canEncrypt = MumeFallbackSocket::supportsEncryption();
    if (offer) {
        offerUnencrypted();
    } else if (!canEncrypt && getConfig().connection.tlsEncryption) {
        sendStatusToUser(REQUIRE_ENCRYPTION_HINT);
    }

    if (offer || !getConfig().connection.proxyConnectionStatus) {
        if (offer) {
            if (canEncrypt) {
                sendSyntaxHintToUser("Or type", "connect", "to try again with encryption.");
            }
        } else {
            sendNewlineToUser();
            sendSyntaxHintToUser("Type", "connect", "to try again.");
        }
        sendPromptToUser();
        m_serverState = ServerStateEnum::Offline;
    } else if (getConfig().general.mapMode == MapModeEnum::OFFLINE) {
        sendNewlineToUser();
        sendStatusToUser("You are now exploring the map offline.");
        sendPromptToUser();
        m_serverState = ServerStateEnum::Offline;
    } else {
        // Terminate connection
        deleteLater();
    }
}

void Proxy::offerUnencrypted()
{
    const auto &settings = getConfig().connection;
    QString msg = QString("%1:%2 could not be reached with encryption. Without it, others can read"
                          " everything you send and receive, including your password.")
                      .arg(settings.remoteServerName)
                      .arg(settings.remotePort);
    if (MumeFallbackSocket::supportsEncryption()
        && isLiveMume(settings.remoteServerName, settings.remotePort)) {
        msg += " This is NOT normal for the live game, and someone may be blocking the encryption"
               " on purpose.";
    }
    sendNewlineToUser();
    sendWarningToUser(
        AnsiWarningMessage{AnsiColor16Enum::WHITE, AnsiColor16Enum::red, "ENCRYPTION WARNING", msg});
    sendSyntaxHintToUser("To take the risk, type",
                         "connect unencrypted",
                         "to connect anyway, without auto-login.");
}

void Proxy::onCertificateRejected(const RejectedCertificate &cert)
{
    // Unlike onMudError(), this never terminates the user's connection,
    // because the user has to be able to respond.
    m_serverState = ServerStateEnum::Offline;

    const bool isLive = isLiveMume(cert.host, cert.port);
    log(QString("Rejected the certificate of %1:%2").arg(cert.host).arg(cert.port));

    const auto color = getRawAnsi(AnsiColor16Enum::WHITE, AnsiColor16Enum::red);
    sendNewlineToUser();
    sendWarningToUser(AnsiWarningMessage{AnsiColor16Enum::WHITE,
                                         AnsiColor16Enum::red,
                                         "ENCRYPTION WARNING",
                                         QString("Can't verify the identity of %1:%2.")
                                             .arg(cert.host)
                                             .arg(cert.port)});
    {
        auto aos = getSendToUserAnsiOstream();
        const auto writeLine = [&aos, &color](const QString &line) {
            aos.writeWithColor(color, mmqt::toStdStringUtf8(line));
            aos.write("\n");
        };
        writeLine(cert.reason);
        writeLine(QString("Certificate expires: %1").arg(cert.expires));
        writeLine(QString("Certificate SHA-256: %1").arg(cert.getFingerprint()));
        aos.write("\n");
        if (isLive) {
            writeLine("This is NOT normal for the live game. Someone may be intercepting your");
            writeLine("connection and could steal your password.");
            writeLine("Check that your computer's date is correct, then try again later or ask");
            writeLine("other players whether MUME has a known certificate problem.");
        } else {
            writeLine("Someone may be intercepting your connection. Only continue if you expected");
            writeLine("this, such as for a test server.");
        }
    }
    sendNewlineToUser();
    if (!getConfig().connection.requireVerified) {
        sendSyntaxHintToUser("To take the risk, type",
                             "connect unverified",
                             "to connect anyway, without auto-login.");
    } else {
        sendStatusToUser(REQUIRE_VERIFIED_HINT);
    }
    sendPromptToUser();
}

void Proxy::userTerminatedConnection()
{
    log("User terminated connection ...");
    getMudParser().onReset();
    deleteLater();
}

void Proxy::mudTerminatedConnection()
{
    if (!isConnected()) {
        return;
    }

    m_serverState = ServerStateEnum::Disconnected;

    getUserTelnet().onRelayEchoMode(true);

    log("Mud terminated connection ...");
    getGameObserver().observeDisconnected();

    sendNewlineToUser();
    sendStatusToUser("MUME closed the connection.");

    if (!getConfig().connection.proxyConnectionStatus) {
        sendNewlineToUser();
        sendSyntaxHintToUser("Type", "connect", "to reconnect.");
        sendPromptToUser();
    } else if (getConfig().general.mapMode == MapModeEnum::OFFLINE) {
        sendNewlineToUser();
        sendStatusToUser("You are now exploring the map offline.");
        sendPromptToUser();
    } else {
        // Terminate connection
        deleteLater();
    }
}

void Proxy::processUserStream()
{
    auto &userSocket = deref(m_userSocket);

    // REVISIT: check return value?
    std::ignore = io::readAllAvailable(userSocket, m_buffer, [this](const QByteArray &byteArray) {
        assert(!byteArray.isEmpty());
        getUserTelnet().onAnalyzeUserStream(TelnetIacBytes{byteArray});
    });
}

void Proxy::onSendToMudSocket(const TelnetIacBytes &bytes)
{
    auto &mudSocket = getMudSocket();
    if (!mudSocket.isConnectedOrConnecting()) {
        sendStatusToUser("MMapper is not connected to MUME.");
        sendSyntaxHintToUser("You can type", "connect", "to play.");
        sendPromptToUser();
        return;
    }

    mudSocket.sendToMud(bytes);
}

bool Proxy::isConnected() const
{
    return m_serverState == ServerStateEnum::Connected;
}

bool Proxy::checkConnectMode(const ConnectModeEnum mode)
{
    const auto &settings = getConfig().connection;
    switch (mode) {
    case ConnectModeEnum::Secure:
        return true;
    case ConnectModeEnum::Unverified:
        if (settings.requireVerified) {
            sendErrorToUser("Your MMapper preferences require a verified server.");
            sendStatusToUser(REQUIRE_VERIFIED_HINT);
            return false;
        }
        if (!getMudSocket().canConnectUnverified()) {
            sendErrorToUser("This server has no rejected certificate to accept.");
            sendSyntaxHintToUser("Type", "connect", "to connect normally.");
            return false;
        }
        return true;
    case ConnectModeEnum::Unencrypted:
        if constexpr (CURRENT_PLATFORM == PlatformEnum::Wasm) {
            sendErrorToUser("Unencrypted connections are not supported in the browser.");
            return false;
        }
        if (settings.tlsEncryption) {
            sendErrorToUser("Your MMapper preferences require encryption.");
            sendStatusToUser(REQUIRE_ENCRYPTION_HINT);
            return false;
        }
        return true;
    }
    std::abort();
}

void Proxy::connectToMud(const ConnectModeEnum mode)
{
    switch (m_serverState) {
    case ServerStateEnum::Connecting:
        sendErrorToUser("You're still connecting.");
        break;

    case ServerStateEnum::Connected:
        sendErrorToUser("You're already connected.");
        break;

    case ServerStateEnum::Disconnecting:
        sendErrorToUser("You're still disconnecting.");
        break;

    case ServerStateEnum::Initialized:
    case ServerStateEnum::Offline:
    case ServerStateEnum::Disconnected:
    case ServerStateEnum::Error: {
        if (getConfig().general.mapMode == MapModeEnum::OFFLINE) {
            sendNewlineToUser();
            sendStatusToUser("MMapper is running in offline mode.");
            sendSyntaxHintToUser("Switch modes and", "connect", "to play MUME.");
            sendToUser(SendToUserSourceEnum::SimulatedOutput,
                       "\n\n"
                       "Welcome to the land of Middle-earth. May your visit here be... interesting.\n"
                       "Never forget! Try to role-play...\n");
            getUserParser().doMove(CommandEnum::LOOK);
            m_serverState = ServerStateEnum::Offline;
            break;
        }

        if (!checkConnectMode(mode)) {
            sendPromptToUser();
            break;
        }

        sendStatusToUser("Connecting...");
        m_serverState = ServerStateEnum::Connecting;
        m_autoLoginAccount.reset();
        switch (mode) {
        case ConnectModeEnum::Secure:
            getMudSocket().connectToHost();
            break;
        case ConnectModeEnum::Unverified:
            getMudSocket().connectToHostUnverified();
            break;
        case ConnectModeEnum::Unencrypted:
            getMudSocket().connectToHostUnencrypted();
            break;
        }
        break;
    }
    }
}

void Proxy::disconnectFromMud()
{
    getUserTelnet().onRelayEchoMode(true);

    switch (m_serverState) {
    case ServerStateEnum::Connecting:
        // REVISIT: Can't we force it to abandon a connection attempt?
        // (The user may not want to wait for the timeout.)
        sendErrorToUser("You're still connecting.");
        break;

    case ServerStateEnum::Offline:
        m_serverState = ServerStateEnum::Initialized;
        sendStatusToUser("You disconnect your simulated link.");
        break;

    case ServerStateEnum::Connected: {
        sendStatusToUser("Disconnecting...");
        m_serverState = ServerStateEnum::Disconnecting;
        getMudSocket().disconnectFromHost();
        sendStatusToUser("Disconnected.");
        m_serverState = ServerStateEnum::Disconnected;
        // The socket's own disconnect signal is ignored from here on (mudTerminatedConnection()
        // only acts while Connected), so tell the observers ourselves.
        getGameObserver().observeDisconnected();
        break;
    }

    case ServerStateEnum::Disconnecting:
        sendErrorToUser("You're still disconnecting.");
        break;

    case ServerStateEnum::Initialized:
    case ServerStateEnum::Disconnected:
    case ServerStateEnum::Error:
        sendErrorToUser("You're not connected.");
        break;
    }
}

bool Proxy::isMudGmcpModuleEnabled(const GmcpModuleTypeEnum &mod) const
{
    return getMudTelnet().isGmcpModuleEnabled(mod);
}

bool Proxy::isUserGmcpModuleEnabled(const GmcpModuleTypeEnum &mod) const
{
    return getUserTelnet().isGmcpModuleEnabled(mod);
}

auto Proxy::getSendToUserAnsiOstream() -> AnsiHelper
{
    return AnsiHelper{m_lifetime, [this](const std::string &s) -> void {
                          sendToUser(SendToUserSourceEnum::FromMMapper, mmqt::toQStringUtf8(s));
                      }};
}

void Proxy::sendWelcomeToUser()
{
    const auto color = whiteOnCyan;
    auto aos = getSendToUserAnsiOstream();
    aos.writeWithColor(color.withBold(), "Welcome to MMapper!");
    if (g_showVersionInWelcomeMessage) {
        aos.writeWithColor(color, " (version ");
        aos.writeWithColor(color, getMMapperVersion());
        aos.writeWithColor(color, ")");
    }
    aos.write("\n");
}

void Proxy::sendWarningToUser(const AnsiWarningMessage &warning)
{
    const auto color = getRawAnsi(warning.fg, warning.bg);
    auto aos = getSendToUserAnsiOstream();
    aos.writeWithColor(color.withBold(), mmqt::toStdStringUtf8(warning.title));
    aos.writeWithColor(color, ": ");
    aos.writeWithColor(color, mmqt::toStdStringUtf8(warning.msg));
    aos.write("\n");
}

void Proxy::sendErrorToUser(const std::string_view msg)
{
    // REVISIT: historically the error message sent by the socket was white on cyan,
    // but the encryption warnings were white on red,
    // so these errors should probably also white on red?
    const volatile bool useRed = true;
    const auto color = useRed ? getRawAnsi(AnsiColor16Enum::WHITE, AnsiColor16Enum::red)
                              : whiteOnCyan;

    auto aos = getSendToUserAnsiOstream();
    if (g_prefixMessagesToUser) {
        aos.writeWithColor(color.withBold(), "Error");
        aos.writeWithColor(color, ": ");
    }
    aos.writeWithColor(color, msg);
    aos.write("\n");
}

void Proxy::sendStatusToUser(const std::string_view msg)
{
    const auto color = whiteOnCyan;
    auto aos = getSendToUserAnsiOstream();
    if (g_prefixMessagesToUser) {
        aos.writeWithColor(color.withBold(), "Status");
        aos.writeWithColor(color, ": ");
    }
    aos.writeWithColor(color, msg);
    aos.write("\n");
}

void Proxy::sendSyntaxHintToUser(const std::string_view before,
                                 const std::string_view cmd,
                                 const std::string_view after)
{
    const auto color = whiteOnCyan;
    const auto bold = color.withBold();
    auto aos = getSendToUserAnsiOstream();
    if (g_prefixMessagesToUser) {
        aos.writeWithColor(bold, "Hint");
        aos.writeWithColor(color, ": ");
    }
    aos.writeWithColor(color, before);
    aos.writeWithColor(color, " ");
    aos.writeWithColor(bold, getConfig().parser.prefixChar);
    aos.writeWithColor(bold, cmd);
    aos.writeWithColor(color, " ");
    aos.writeWithColor(color, after);
    aos.write("\n");
}

void Proxy::sendNewlineToUser()
{
    // TODO: find a way to avoid sending extra newlines when we assume a prompt exists,
    // and also find a way to re-send the prompt if we overwrite it.
    sendToUser(SendToUserSourceEnum::FromMMapper, "\n");
}

void Proxy::sendPromptToUser()
{
    // REVISIT: which one should this go to?
    getUserParser().sendPromptToUser();
}

void Proxy::log(const QString &msg)
{
    getHost().log("Proxy", msg);
}
