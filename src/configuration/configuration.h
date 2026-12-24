#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Ulf Hermann <ulfonk_mennhar@gmx.de> (Alve)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/Array.h"
#include "../global/ConfigConsts-Computed.h"
#include "../global/ConfigConsts.h"
#include "../global/ConfigEnums.h"
#include "../global/Consts.h"
#include "../global/FixedPoint.h"
#include "../global/NamedColors.h"
#include "../global/RuleOf5.h"
#include "../global/Signal2.h"
#include "GroupConfig.h"
#include "NamedConfig.h"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtCore>
#include <QtGlobal>

#undef TRANSPARENT // Bad dog, Microsoft; bad dog!!!

#define SUBGROUP() \
    friend class Configuration; \
    void read(const QSettings &conf); \
    void write(QSettings &conf) const

class NODISCARD Configuration final
{
public:
    void read();
    void write() const;
    // Writes only what the Communications Panel has heard from MUME, not the user's choices.
    void writeCommunicationsChannels() const;
    void reset();

    void readFrom(QSettings &conf);
    void writeTo(QSettings &conf) const;

public:
    struct NODISCARD GeneralSettings final
    {
    private:
        ChangeMonitor m_changeMonitor;
        ThemeEnum m_theme = ThemeEnum::System;

    public:
        explicit GeneralSettings() = default;
        ~GeneralSettings() = default;
        DELETE_CTORS_AND_ASSIGN_OPS(GeneralSettings);

    public:
        NODISCARD ThemeEnum getTheme() const { return m_theme; }
        void setTheme(const ThemeEnum theme)
        {
            m_theme = theme;
            m_changeMonitor.notifyAll();
        }

        void registerChangeCallback(const ChangeMonitor::Lifetime &lifetime,
                                    const ChangeMonitor::Function &callback)
        {
            return m_changeMonitor.registerChangeCallback(lifetime, callback);
        }

    public:
        bool firstRun = false;
        QByteArray windowGeometry;
        QByteArray windowState;
        // Dock/toolbar state used while the window is in the compact layout
        // (see MainWindow::setCompactLayout()); kept apart from
        // windowState so the two layouts never overwrite each other.
        QByteArray windowStateCompact;
        bool alwaysOnTop = false;
        bool showStatusBar = true;
        bool showScrollBars = true;
        bool showMenuBar = true;
        MapModeEnum mapMode = MapModeEnum::PLAY;
        GameClientEnum gameClient = GameClientEnum::ASK;
        bool checkForUpdate = true;
        // Global multiplier applied to the application's default font point
        // size at startup; 1.0 = unchanged (byte-for-byte no-op).
        double uiFontScale = 1.0;
        CharacterEncodingEnum characterEncoding = CharacterEncodingEnum::UTF8;

    private:
        SUBGROUP();
    } general;

    struct NODISCARD ConnectionSettings final
    {
        QString remoteServerName; /// Remote host and port settings
        uint16_t remotePort = 0u;
        uint16_t localPort = 0u; /// Port to bind to on local machine
        bool tlsEncryption = false;
        bool requireVerified = true; /// Never offer to connect if the certificate is invalid
        QString webSocketUrl;        /// Used if a direct connection fails; empty for the default
        bool proxyConnectionStatus = false;
        bool proxyListensOnAnyInterface = false;

    private:
        SUBGROUP();
    } connection;

    struct NODISCARD ParserSettings final
    {
        QString roomNameColor; // ANSI room name color
        QString roomDescColor; // ANSI room descriptions color
        char prefixChar = char_consts::C_UNDERSCORE;
        bool encodeEmoji = true;
        bool decodeEmoji = true;

    private:
        SUBGROUP();
    } parser;

    struct NODISCARD MumeClientProtocolSettings final
    {
        bool internalRemoteEditor = false;
        QString externalRemoteEditorCommand;

    private:
        SUBGROUP();
    } mumeClientProtocol;

    struct NODISCARD MumeNativeSettings final
    {
        /* serialized */
        bool emulatedExits = false;
        bool showHiddenExitFlags = false;
        bool showNotes = false;

    private:
        SUBGROUP();
    } mumeNative;

#define XFOREACH_CANVAS_NAMED_COLOR_OPTIONS(X) \
    X(backgroundColor, BACKGROUND) \
    X(connectionNormalColor, CONNECTION_NORMAL) \
    X(roomDarkColor, ROOM_DARK) \
    X(roomDarkLitColor, ROOM_NO_SUNDEATH)

    struct CanvasNamedColorOptions;
    struct NODISCARD ResolvedCanvasNamedColorOptions final
    {
#define X_DECL(_id, _name) Color _id;
        XFOREACH_CANVAS_NAMED_COLOR_OPTIONS(X_DECL)
#undef X_DECL
        void setFrom(const CanvasNamedColorOptions &);
    };

    struct NODISCARD CanvasNamedColorOptions
    {
#define X_DECL(_id, _name) XNamedColor _id{NamedColorEnum::_name};
        XFOREACH_CANVAS_NAMED_COLOR_OPTIONS(X_DECL)
#undef X_DECL

        NODISCARD std::shared_ptr<const ResolvedCanvasNamedColorOptions> clone() const
        {
            auto pResult = std::make_shared<ResolvedCanvasNamedColorOptions>();
            auto &result = deref(pResult);
            result.setFrom(*this);
            return pResult;
        }
    };

    struct NODISCARD CanvasSettings final : public CanvasNamedColorOptions
    {
        NamedConfig<int> antialiasingSamples{"ANTIALIASING_SAMPLES", 0};
        // Percentage of the display resolution the map is rendered at; below
        // 100 the offscreen framebuffer shrinks accordingly (see
        // Legacy::Functions::setRenderScale()).
        NamedConfig<int> renderScale{"RENDER_SCALE", 100};
        NamedConfig<bool> trilinearFiltering{"TRILINEAR_FILTERING", true};
        NamedConfig<bool> showMissingMapId{"SHOW_MISSING_MAPID", false};
        NamedConfig<bool> showUnsavedChanges{"SHOW_UNSAVED_CHANGES", false};
        NamedConfig<bool> showUnmappedExits{"SHOW_UNMAPPED_EXITS", false};
        NamedConfig<QString> mapFontFamily{"MAP_FONT_FAMILY", QStringLiteral("Cantarell")};
        NamedConfig<int> mapFontPointSize{"MAP_FONT_POINT_SIZE", platformPointSize(11)};
        bool drawUpperLayersTextured = false;
        bool drawDoorNames = false;
        bool softwareOpenGL = false;
        QString resourcesDirectory;

        // not saved yet:
        bool drawCharBeacons = true;
        float charBeaconScaleCutoff = 0.4f;
        float doorNameScaleCutoff = 0.4f;
        float infomarkScaleCutoff = 0.25f;
        float extraDetailScaleCutoff = 0.15f;

        MMapper::Array<int, 3> mapRadius{100, 100, 100};

        NamedConfig<int> weatherAtmosphereIntensity{"WEATHER_ATMOSPHERE_INTENSITY", 50};
        NamedConfig<int> weatherPrecipitationIntensity{"WEATHER_PRECIPITATION_INTENSITY", 50};
        NamedConfig<int> weatherTimeOfDayIntensity{"WEATHER_TIME_OF_DAY_INTENSITY", 50};
        NamedConfig<SeasonalTilesetEnum> seasonalTileset{"SEASONAL_TILESET",
                                                         SeasonalTilesetEnum::Auto};

        struct NODISCARD Advanced final
        {
            NamedConfig<bool> use3D{"MMAPPER_3D", true};
            NamedConfig<bool> autoTilt{"MMAPPER_AUTO_TILT", true};
            NamedConfig<bool> printPerfStats{"MMAPPER_GL_PERFSTATS", IS_DEBUG_BUILD};
            FixedPoint<0> maximumFps{4, 240, 60};

            // 5..90 degrees
            FixedPoint<1> fov{50, 900, 765};
            // 0..90 degrees
            FixedPoint<1> verticalAngle{0, 900, 450};
            // -180..180 degrees
            FixedPoint<1> horizontalAngle{-1800, 1800, 0};
            // 1..10 rooms
            FixedPoint<1> layerHeight{10, 100, 15};

        public:
            void registerChangeCallback(const ChangeMonitor::Lifetime &lifetime,
                                        const ChangeMonitor::Function &callback);

            Advanced();
        } advanced;

    private:
        SUBGROUP();
    } canvas;

    struct NODISCARD NamedColorOptions;
    struct NODISCARD ResolvedNamedColorOptions final
    {
#define X_DECL(_id, _name) XNamedColor _id{NamedColorEnum::_id};
        XFOREACH_NAMED_COLOR_OPTIONS(X_DECL)
#undef X_DECL

        void setFrom(const NamedColorOptions &);
    };

    struct NODISCARD NamedColorOptions
    {
#define X_DECL(_id, _name) XNamedColor _id{NamedColorEnum::_id};
        XFOREACH_NAMED_COLOR_OPTIONS(X_DECL)
#undef X_DECL
        NamedColorOptions() = default;
        void resetToDefaults();

        NODISCARD std::shared_ptr<const ResolvedNamedColorOptions> clone() const
        {
            auto pResult = std::make_shared<ResolvedNamedColorOptions>();
            auto &result = deref(pResult);
            result.setFrom(*this);
            return pResult;
        }
    };

    struct NODISCARD ColorSettings final : public NamedColorOptions
    {
        // TODO: save color settings
        // TODO: record which named colors require a full map update.

    private:
        SUBGROUP();
    } colorSettings;

    struct NODISCARD AccountSettings final
    {
        QString accountName;
        bool accountPassword = false;
        bool rememberLogin = false;

    private:
        SUBGROUP();
    } account;

    struct NODISCARD AutoLoadSettings final
    {
        bool autoLoadMap = false;
        QString fileName;
        QString lastMapDirectory;

    private:
        SUBGROUP();
    } autoLoad;

    struct NODISCARD AutoLogSettings final
    {
        QString autoLogDirectory;
        bool autoLog = false;
        AutoLoggerEnum cleanupStrategy = AutoLoggerEnum::DeleteDays;
        int deleteWhenLogsReachDays = 0;
        int deleteWhenLogsReachBytes = 0;
        bool askDelete = false;
        int rotateWhenLogsReachBytes = 0;

    private:
        SUBGROUP();
    } autoLog;

    struct NODISCARD PathMachineSettings final
    {
        double acceptBestRelative = 0.0;
        double acceptBestAbsolute = 0.0;
        double newRoomPenalty = 0.0;
        double multipleConnectionsPenalty = 0.0;
        double correctPositionBonus = 0.0;
        int maxPaths = 0;
        int matchingTolerance = 0;

    private:
        SUBGROUP();
    } pathMachine;

    struct NODISCARD GroupManagerSettings final
    {
        QColor color;
        QColor npcColor;
        bool npcColorOverride = false;
        bool npcSortBottom = false;
        bool npcHide = false;

    private:
        SUBGROUP();
    } groupManager;

    struct NODISCARD MumeClockSettings final
    {
        int64_t startEpoch = 0;
        bool display = false;

    private:
        SUBGROUP();
    } mumeClock;

    struct NODISCARD AdventurePanelSettings final
    {
    private:
        ChangeMonitor m_changeMonitor;
        bool m_displayXPStatus = false;

    public:
        explicit AdventurePanelSettings() = default;
        ~AdventurePanelSettings() = default;
        DELETE_CTORS_AND_ASSIGN_OPS(AdventurePanelSettings);

    public:
        NODISCARD bool getDisplayXPStatus() const { return m_displayXPStatus; }
        void setDisplayXPStatus(const bool display)
        {
            m_displayXPStatus = display;
            m_changeMonitor.notifyAll();
        }

        void registerChangeCallback(const ChangeMonitor::Lifetime &lifetime,
                                    const ChangeMonitor::Function &callback)
        {
            return m_changeMonitor.registerChangeCallback(lifetime, callback);
        }

    private:
        SUBGROUP();
    } adventurePanel;

    struct NODISCARD CommunicationsPanelSettings final
    {
    private:
        ChangeMonitor m_changeMonitor;
        // Channels are stored by Comm.Channel name; the lists hold what is switched off,
        // so channels MUME adds later are shown.
        QStringList m_hiddenChannelTabs;
        QStringList m_channelsHiddenFromAll;
        bool m_showOwnChannelMessages = true;
        bool m_countUnreadMessages = true;
        ChannelTagEnum m_channelTag = ChannelTagEnum::FULL;
        ChannelNameEnum m_channelNames = ChannelNameEnum::COMMAND;
        ChannelColorsEnum m_channelColors = ChannelColorsEnum::MUME;
        // Colours the player picked, by channel, e.g. "[1;32m"; they win over the preset.
        // An empty colour is "no colour".
        QHash<QString, QString> m_customChannelColors;
        // Every channel MUME has listed, in its order, with its command and caption,
        // so tabs and the preferences page work before MUME sends the list again.
        QStringList m_knownChannels;
        QHash<QString, QString> m_channelCommands;
        QHash<QString, QString> m_channelCaptions;
        // Names the player gave channels; they win over the command or caption.
        QHash<QString, QString> m_renamedChannels;
        // Channels that have had a message: only these get a tab.
        QStringList m_heardChannels;
        // Per channel, talker types (e.g. "npc") of messages it has had, and those hidden.
        QHash<QString, QStringList> m_heardTalkerTypes;
        QHash<QString, QStringList> m_hiddenTalkerTypes;

    public:
        explicit CommunicationsPanelSettings() = default;
        ~CommunicationsPanelSettings() = default;
        DELETE_CTORS_AND_ASSIGN_OPS(CommunicationsPanelSettings);

    public:
        NODISCARD bool isChannelTabShown(const QString &channel) const
        {
            return !m_hiddenChannelTabs.contains(channel);
        }
        void setChannelTabShown(const QString &channel, const bool show)
        {
            setListed(m_hiddenChannelTabs, channel, !show);
        }

        NODISCARD bool isChannelShownInAll(const QString &channel) const
        {
            return !m_channelsHiddenFromAll.contains(channel);
        }
        void setChannelShownInAll(const QString &channel, const bool show)
        {
            setListed(m_channelsHiddenFromAll, channel, !show);
        }

        NODISCARD ChannelTagEnum getChannelTag() const { return m_channelTag; }
        void setChannelTag(const ChannelTagEnum tag)
        {
            if (m_channelTag != tag) {
                m_channelTag = tag;
                m_changeMonitor.notifyAll();
            }
        }

        NODISCARD ChannelNameEnum getChannelNames() const { return m_channelNames; }
        void setChannelNames(const ChannelNameEnum names)
        {
            if (m_channelNames != names) {
                m_channelNames = names;
                m_changeMonitor.notifyAll();
            }
        }

        // The preset colours of the channels' lines and tabs; see ChannelColors.
        // Picking a preset starts afresh: the colours picked for single channels are dropped.
        NODISCARD ChannelColorsEnum getChannelColors() const { return m_channelColors; }
        void setChannelColors(const ChannelColorsEnum colors)
        {
            if (m_channelColors != colors || !m_customChannelColors.isEmpty()) {
                m_channelColors = colors;
                m_customChannelColors.clear();
                m_changeMonitor.notifyAll();
            }
        }
        // The colour the player picked for the channel, if any (maybe empty: no colour).
        NODISCARD std::optional<QString> getCustomChannelColor(const QString &channel) const
        {
            if (const auto it = m_customChannelColors.find(channel);
                it != m_customChannelColors.end()) {
                return it.value();
            }
            return std::nullopt;
        }
        void setCustomChannelColor(const QString &channel, const QString &color)
        {
            if (getCustomChannelColor(channel) != color) {
                m_customChannelColors.insert(channel, color);
                m_changeMonitor.notifyAll();
            }
        }
        // Back to the preset's colour.
        void resetChannelColor(const QString &channel)
        {
            if (m_customChannelColors.remove(channel)) {
                m_changeMonitor.notifyAll();
            }
        }

        // MUME has about a dozen channels; this bounds what a server can make us save.
        static constexpr const int MAX_CHANNELS = 64;

        struct NODISCARD ChannelInfo final
        {
            QString name;    // e.g. "socials"
            QString command; // e.g. "smile"; may be empty
            QString caption; // e.g. "Socials"; may be empty
        };
        // Adds new channels at the end and updates their command and caption;
        // empty ones are kept as they were. Returns whether anything changed.
        bool rememberChannels(const std::vector<ChannelInfo> &channels);
        // Records that a channel has had a message. If there is no room for a new one, it
        // takes the place of a channel that never had one. Returns whether anything changed.
        bool rememberHeardChannel(const QString &channel);
        NODISCARD const QStringList &getKnownChannels() const { return m_knownChannels; }

        // The channel's name on its tab: the player's name for it, if any, else the default.
        NODISCARD QString getChannelLabel(const QString &channel) const;
        // The command or caption, as chosen with setChannelNames(), else the channel name.
        NODISCARD QString getDefaultChannelLabel(const QString &channel) const;
        // An empty label, or the default one, removes the player's name.
        void setChannelLabel(const QString &channel, const QString &label);
        NODISCARD bool isChannelRenamed(const QString &channel) const
        {
            return m_renamedChannels.contains(channel);
        }

        NODISCARD bool isChannelHeard(const QString &channel) const
        {
            return m_heardChannels.contains(channel);
        }
        void setChannelHeard(const QString &channel)
        {
            if (m_knownChannels.contains(channel)) {
                setListed(m_heardChannels, channel, true);
            }
        }

        // Talker types are keys like "npc" or "enemy"; see CommLogFormat.
        NODISCARD QStringList getHeardTalkerTypes(const QString &channel) const
        {
            return m_heardTalkerTypes.value(channel);
        }
        void setTalkerTypeHeard(const QString &channel, const QString &type)
        {
            if (m_knownChannels.contains(channel)) {
                setListedIn(m_heardTalkerTypes, channel, type, true);
            }
        }
        NODISCARD bool isTalkerTypeShown(const QString &channel, const QString &type) const
        {
            return !m_hiddenTalkerTypes.value(channel).contains(type);
        }
        void setTalkerTypeShown(const QString &channel, const QString &type, const bool show)
        {
            setListedIn(m_hiddenTalkerTypes, channel, type, !show);
        }
        // Talker types hidden on any channel, by channel.
        NODISCARD const QHash<QString, QStringList> &getHiddenTalkerTypes() const
        {
            return m_hiddenTalkerTypes;
        }

        NODISCARD bool getShowOwnChannelMessages() const { return m_showOwnChannelMessages; }
        void setShowOwnChannelMessages(const bool show)
        {
            m_showOwnChannelMessages = show;
            m_changeMonitor.notifyAll();
        }

        // Tabs not shown count new messages, e.g. "tell (2)".
        NODISCARD bool getCountUnreadMessages() const { return m_countUnreadMessages; }
        void setCountUnreadMessages(const bool count)
        {
            m_countUnreadMessages = count;
            m_changeMonitor.notifyAll();
        }

        void registerChangeCallback(const ChangeMonitor::Lifetime &lifetime,
                                    const ChangeMonitor::Function &callback)
        {
            return m_changeMonitor.registerChangeCallback(lifetime, callback);
        }

    private:
        // setListed() on the channel's list in the map; an empty list is removed.
        void writeChannels(QSettings &conf) const;
        void setListedIn(QHash<QString, QStringList> &map,
                         const QString &channel,
                         const QString &value,
                         bool listed);
        void setListed(QStringList &list, const QString &channel, const bool listed)
        {
            if (list.contains(channel) == listed) {
                return;
            }
            if (listed) {
                list.append(channel);
            } else {
                list.removeAll(channel);
            }
            m_changeMonitor.notifyAll();
        }

        SUBGROUP();
    } communicationsPanel;

    // Saves one change made in the Communications Panel itself: applies it to the saved
    // settings, so that changes still pending in Preferences are not saved along with it.
    void saveCommunicationsPanelChange(
        const std::function<void(CommunicationsPanelSettings &)> &apply) const;

    struct NODISCARD AudioSettings final
    {
    public:
        // The level a channel gets when it is turned on from 0.
        static constexpr int DEFAULT_VOLUME = 50;

    private:
        ChangeMonitor m_changeMonitor;
        int m_musicVolume = 0;
        int m_soundVolume = 0;
        QByteArray m_outputDeviceId;
        bool m_unlocked = false;

    public:
        explicit AudioSettings() = default;
        ~AudioSettings() = default;
        DELETE_CTORS_AND_ASSIGN_OPS(AudioSettings);

    public:
        NODISCARD int getMusicVolume() const { return m_musicVolume; }
        void setMusicVolume(const int volume)
        {
            m_musicVolume = volume;
            m_changeMonitor.notifyAll();
        }

        NODISCARD int getSoundVolume() const { return m_soundVolume; }
        void setSoundVolume(const int volume)
        {
            m_soundVolume = volume;
            m_changeMonitor.notifyAll();
        }

        NODISCARD const QByteArray &getOutputDeviceId() const { return m_outputDeviceId; }
        void setOutputDeviceId(const QByteArray &id)
        {
            m_outputDeviceId = id;
            m_changeMonitor.notifyAll();
        }

        NODISCARD bool isUnlocked() const { return m_unlocked; }
        void setUnlocked()
        {
            m_unlocked = true;
            m_changeMonitor.notifyAll();
        }

        void registerChangeCallback(const ChangeMonitor::Lifetime &lifetime,
                                    const ChangeMonitor::Function &callback)
        {
            return m_changeMonitor.registerChangeCallback(lifetime, callback);
        }

    private:
        SUBGROUP();
    } audio;

    struct NODISCARD IntegratedMudClientSettings final
    {
        QString font;
        QColor foregroundColor;
        QColor backgroundColor;
        QString commandEchoColor;
        QString commandSeparator;
        int columns = 0;
        int rows = 0;
        int linesOfScrollback = 0;
        int linesOfInputHistory = 0;
        int tabCompletionDictionarySize = 0;
        bool clearInputOnEnter = false;
        bool autoResizeTerminal = false;
        int linesOfPeekPreview = 0;
        bool audibleBell = false;
        bool visualBell = false;
        bool useCommandSeparator = false;

    private:
        SUBGROUP();
    } integratedClient;

    struct NODISCARD RoomPanelSettings final
    {
        QByteArray geometry;

    private:
        SUBGROUP();
    } roomPanel;

    struct NODISCARD InfomarksDialog final
    {
        QByteArray geometry;

    private:
        SUBGROUP();
    } infomarksDialog;

    struct NODISCARD RoomEditDialog final
    {
        QByteArray geometry;

    private:
        SUBGROUP();
    } roomEditDialog;

    struct NODISCARD FindRoomsDialog final
    {
        QByteArray geometry;

    private:
        SUBGROUP();
    } findRoomsDialog;

    GroupConfig hotkeys;

public:
    DELETE_CTORS_AND_ASSIGN_OPS(Configuration);

private:
    Configuration();
    friend Configuration &setConfig();
};

#undef SUBGROUP

/// Must be called before you can call setConfig() or getConfig().
/// Please don't try to cheat it. Only call this function from main().
void setEnteredMain();
/// Returns a reference to the application configuration object.
NODISCARD Configuration &setConfig();
NODISCARD const Configuration &getConfig();

using SharedCanvasNamedColorOptions
    = std::shared_ptr<const Configuration::ResolvedCanvasNamedColorOptions>;
using SharedNamedColorOptions = std::shared_ptr<const Configuration::ResolvedNamedColorOptions>;

const Configuration::ResolvedCanvasNamedColorOptions &getCanvasNamedColorOptions();
const Configuration::ResolvedNamedColorOptions &getNamedColorOptions();

struct NODISCARD ThreadLocalNamedColorRaii final
{
    explicit ThreadLocalNamedColorRaii(SharedCanvasNamedColorOptions canvasNamedColorOptions,
                                       SharedNamedColorOptions namedColorOptions);
    ~ThreadLocalNamedColorRaii();
};
