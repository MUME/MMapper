// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Ulf Hermann <ulfonk_mennhar@gmx.de> (Alve)
// Author: Marek Krejza <krejza@gmail.com> (Caligor)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "configuration.h"

#include "../global/utils.h"

#include <algorithm>
#include <cassert>
#include <mutex>
#include <optional>
#include <thread>

#include <QByteArray>
#include <QChar>
#include <QDir>
#include <QHostInfo>
#include <QString>
#include <QStringList>

#undef TRANSPARENT // Bad dog, Microsoft; bad dog!!!

namespace { // anonymous

std::thread::id g_thread{};
std::atomic_bool g_config_enteredMain{false};

thread_local SharedCanvasNamedColorOptions tl_canvas_named_color_options;
thread_local SharedNamedColorOptions tl_named_color_options;

NODISCARD const char *getPlatformEditor()
{
    switch (CURRENT_PLATFORM) {
    case PlatformEnum::Windows:
        return "notepad";

    case PlatformEnum::Mac:
        return "open -W -n -t";

    case PlatformEnum::Linux:
        // add .txt extension and use xdg-open instead?
        // or if xdg-open doesn't exist, then you can
        // look for gnome-open, mate-open, etc.
        return "gedit";

    case PlatformEnum::Wasm:
    case PlatformEnum::Unknown:
    default:
        return "";
    }
}

} // namespace

/*
 * TODO: Make a dialog asking if the user wants to import settings
 * from an older version of MMapper, and then change the organization name
 * to reflect that it's an open source project that's not Caligor's
 * personal project anymore.
 *
 * Also, don't use space, because it will be a file name on disk.
 */
#define ConstString static constexpr const char *const
ConstString SETTINGS_ORGANIZATION = "MUME";
ConstString OLD_SETTINGS_ORGANIZATION = "Caligor soft";
ConstString SETTINGS_APPLICATION = "MMapper2";
ConstString SETTINGS_FIRST_TIME_KEY = "General/Run first time";

class NODISCARD Settings final
{
private:
    static constexpr const char *const MMAPPER_PROFILE_PATH = "MMAPPER_PROFILE_PATH";

private:
    std::optional<QSettings> m_settings;

private:
    NODISCARD static bool isValid(const QFile &file)
    {
        const QFileInfo info{file};
        return !info.isDir() && info.exists() && info.isReadable() && info.isWritable();
    }

    NODISCARD static bool isValid(const QString &fileName)
    {
        const QFile file{fileName};
        return isValid(file);
    }

    static void tryCopyOldSettings();

private:
    void initSettings();

public:
    DELETE_CTORS_AND_ASSIGN_OPS(Settings);
    Settings() { initSettings(); }
    ~Settings() = default;
    explicit operator QSettings &()
    {
        if (!m_settings) {
            throw std::runtime_error("object does not exist");
        }
        return m_settings.value();
    }
};

void Settings::initSettings()
{
    if (m_settings) {
        throw std::runtime_error("object already exists");
    }

    // NOTE: mutex guards read/write access to g_path from multiple threads,
    // since the static variable can be set to nullptr on spurious failure.
    static std::mutex g_mutex;
    std::lock_guard<std::mutex> lock{g_mutex};

    static auto g_path = qgetenv(MMAPPER_PROFILE_PATH);

    if (g_path != nullptr) {
        // NOTE: QMessageLogger quotes QString by default, but doesn't quote const char*.
        const QString pathString{g_path};

        static std::once_flag attempt_flag;
        std::call_once(attempt_flag, [&pathString] {
            qInfo() << "Attempting to use settings from" << pathString
                    << "(specified by environment variable" << QString{MMAPPER_PROFILE_PATH}
                    << ")...";
        });

        if (!isValid(pathString)) {
            qWarning() << "Falling back to default settings path because" << pathString
                       << "is not a writable file.";
            g_path = nullptr;
        } else {
            try {
                m_settings.emplace(pathString, QSettings::IniFormat);
            } catch (...) {
                qInfo() << "Exception loading settings for " << pathString
                        << "; falling back to default settings...";
                g_path = nullptr;
            }
        }
    }

    if (!m_settings) {
        tryCopyOldSettings();
        m_settings.emplace(SETTINGS_ORGANIZATION, SETTINGS_APPLICATION);
    }

    static std::once_flag success_flag;
    std::call_once(success_flag, [this] {
        auto &&info = qInfo();
        info << "Using settings from" << QString{static_cast<QSettings &>(*this).fileName()};
        if (g_path == nullptr) {
            info << "(Hint: Environment variable" << QString{MMAPPER_PROFILE_PATH}
                 << "overrides the default).";
        } else {
            info << ".";
        }
    });
}

//
// NOTES:
//
// * Avoiding using global QSettings& getSettings() because the QSettings object
//   maintains some state, so it's better to construct a new one each time.
//
// * Declaring an object via macro instead of just calling a function is necessary
//   because we have two object construction paths, and we attempt to access the
//   value after its construction, so we can't use RVO to avoid copy/move
//   construction of the QSettings object.
//
// * Using a separate reference because macros use "conf.beginGroup()", but
//   "operator T&" is never selected when used with (non-existent) "operator.".
//   Instead, we could use "conf->beginGroup()" with "QSettings* operator->()"
//   to avoid needing to declare a QSettings& reference.

#define SETTINGS(conf) \
    Settings settings; \
    QSettings &conf = static_cast<QSettings &>(settings)

ConstString GRP_ADVENTURE_PANEL = "Adventure Panel";
ConstString GRP_COMMUNICATIONS_PANEL = "Communications Panel";
ConstString GRP_AUDIO = "Audio";
ConstString GRP_ACCOUNT = "Account";
ConstString GRP_AUTO_LOAD_WORLD = "Auto load world";
ConstString GRP_AUTO_LOG = "Auto log";
ConstString GRP_CANVAS = "Canvas";
ConstString GRP_CONNECTION = "Connection";
ConstString GRP_FINDROOMS_DIALOG = "FindRooms Dialog";
ConstString GRP_GENERAL = "General";
ConstString GRP_GROUP_MANAGER = "Group Manager";
ConstString GRP_HOTKEYS = "Hotkeys";
ConstString GRP_INFOMARKS_DIALOG = "InfoMarks Dialog";
ConstString GRP_INTEGRATED_MUD_CLIENT = "Integrated Mud Client";
ConstString GRP_MUME_CLIENT_PROTOCOL = "Mume client protocol";
ConstString GRP_MUME_CLOCK = "Mume Clock";
ConstString GRP_MUME_NATIVE = "Mume native";
ConstString GRP_PARSER = "Parser";
ConstString GRP_PATH_MACHINE = "Path Machine";
ConstString GRP_ROOM_PANEL = "Room Panel";
ConstString GRP_ROOMEDIT_DIALOG = "RoomEdit Dialog";

Configuration::Configuration()
    : hotkeys(GRP_HOTKEYS)
{
    read(); // read the settings or set them to the default values
}

ConstString KEY_ABSOLUTE_PATH_ACCEPTANCE = "absolute path acceptance";
ConstString KEY_ACCOUNT_NAME = "account name";
ConstString KEY_ACCOUNT_PASSWORD = "account password";
ConstString KEY_ALWAYS_ON_TOP = "Always On Top";
ConstString KEY_SHOW_STATUS_BAR = "Show Status Bar";
ConstString KEY_SHOW_SCROLL_BARS = "Show Scroll Bars";
ConstString KEY_SHOW_MENU_BAR = "Show Menu Bar";
ConstString KEY_AUTO_LOAD = "Auto load";
ConstString KEY_AUTO_RESIZE_TERMINAL = "Auto resize terminal";
ConstString KEY_BACKGROUND_COLOR = "Background color";
ConstString KEY_CHARACTER_ENCODING = "Character encoding";
ConstString KEY_CHECK_FOR_UPDATE = "Check for update";
ConstString KEY_UI_FONT_SCALE = "UI Font Scale";
ConstString KEY_CLEAR_INPUT_ON_ENTER = "Clear input on enter";
ConstString KEY_COLUMNS = "Columns";
ConstString KEY_COMMAND_ECHO_ANSI_COLOR = "Command echo ANSI color";
ConstString KEY_COMMAND_PREFIX_CHAR = "Command prefix character";
ConstString KEY_CONNECTION_NORMAL_COLOR = "Connection normal color";
ConstString KEY_CORRECT_POSITION_BONUS = "correct position bonus";
ConstString KEY_DISPLAY_XP_STATUS = "Display XP status bar widget";
ConstString KEY_HIDDEN_CHANNEL_TABS = "Hidden channel tabs";
ConstString KEY_CHANNELS_HIDDEN_FROM_ALL = "Channels hidden from All";
ConstString KEY_SHOW_OWN_CHANNEL_MESSAGES = "Show own channel messages";
ConstString KEY_COUNT_UNREAD_MESSAGES = "Count unread messages";
ConstString KEY_KNOWN_CHANNELS = "Channels";
ConstString KEY_CHANNEL_COMMANDS = "Channel commands";
ConstString KEY_CHANNEL_CAPTIONS = "Channel captions";
ConstString KEY_RENAMED_CHANNELS = "Renamed channels";
ConstString KEY_CHANNEL_NAMES = "Channel names";
ConstString KEY_HEARD_CHANNELS = "Channels with messages";
ConstString KEY_HEARD_TALKER_TYPES = "Talker types with messages";
ConstString KEY_HIDDEN_TALKER_TYPES = "Hidden talker types";
ConstString KEY_CHANNEL_TAGS = "Channel tags in All";
ConstString KEY_CHANNEL_COLORS = "Channel colors";
ConstString KEY_CUSTOM_CHANNEL_COLORS = "Custom channel colors";
ConstString KEY_DISPLAY_CLOCK = "Display clock";
ConstString KEY_DRAW_DOOR_NAMES = "Draw door names";
ConstString KEY_DRAW_NOT_MAPPED_EXITS = "Draw not mapped exits";
ConstString KEY_DRAW_UPPER_LAYERS_TEXTURED = "Draw upper layers textured";
ConstString KEY_EMOJI_ENCODE = "encode emoji";
ConstString KEY_EMOJI_DECODE = "decode emoji";
ConstString KEY_EMULATED_EXITS = "Emulated Exits";
ConstString KEY_EXTERNAL_EDITOR_COMMAND = "External editor command";
ConstString KEY_FILE_NAME = "File name";
ConstString KEY_GROUP_YOUR_COLOR = "color";
ConstString KEY_GROUP_NPC_COLOR = "npc color";
ConstString KEY_GROUP_NPC_COLOR_OVERRIDE = "npc color override";
ConstString KEY_GROUP_NPC_SORT_BOTTOM = "npc sort bottom";
ConstString KEY_GROUP_NPC_HIDE = "npc hide";
ConstString KEY_AUTO_LOG = "Auto log";
ConstString KEY_AUTO_LOG_ASK_DELETE = "Auto log ask before deleting";
ConstString KEY_AUTO_LOG_CLEANUP_STRATEGY = "Auto log cleanup strategy";
ConstString KEY_AUTO_LOG_DELETE_AFTER_DAYS = "Auto log delete after X days";
ConstString KEY_AUTO_LOG_DELETE_AFTER_BYTES = "Auto log delete after X bytes";
ConstString KEY_AUTO_LOG_DIRECTORY = "Auto log directory";
ConstString KEY_AUTO_LOG_ROTATE_SIZE_BYTES = "Auto log rotate after X bytes";
ConstString KEY_FONT = "Font";
ConstString KEY_FOREGROUND_COLOR = "Foreground color";
ConstString KEY_3D_CANVAS = "canvas.advanced.use3D";
ConstString KEY_3D_AUTO_TILT = "canvas.advanced.autoTilt";
ConstString KEY_3D_PERFSTATS = "canvas.advanced.printPerfStats";
ConstString KEY_MAXIMUM_FPS = "canvas.advanced.maximumFps";
ConstString KEY_3D_FOV = "canvas.advanced.fov";
ConstString KEY_3D_VERTICAL_ANGLE = "canvas.advanced.verticalAngle";
ConstString KEY_3D_HORIZONTAL_ANGLE = "canvas.advanced.horizontalAngle";
ConstString KEY_3D_LAYER_HEIGHT = "canvas.advanced.layerHeight";
ConstString KEY_LAST_MAP_LOAD_DIRECTORY = "Last map load directory";
ConstString KEY_LINES_OF_INPUT_HISTORY = "Lines of input history";
ConstString KEY_LINES_OF_PEEK_PREVIEW = "Lines of peek preview";
ConstString KEY_LINES_OF_SCROLLBACK = "Lines of scrollback";
ConstString KEY_PROXY_LOCAL_PORT = "Local port number";
ConstString KEY_MAP_MODE = "Map Mode";
ConstString KEY_GAME_CLIENT = "Game Client";
ConstString KEY_MUSIC_VOLUME = "Music volume";
ConstString KEY_SOUND_VOLUME = "Sound volume";
ConstString KEY_AUDIO_OUTPUT_DEVICE = "Audio output device";
ConstString KEY_AUDIO_UNLOCKED = "Audio unlocked";
ConstString KEY_MAXIMUM_NUMBER_OF_PATHS = "maximum number of paths";
ConstString KEY_MULTIPLE_CONNECTIONS_PENALTY = "multiple connections penalty";
ConstString KEY_MUME_START_EPOCH = "Mume start epoch";
ConstString KEY_NUMBER_OF_ANTI_ALIASING_SAMPLES = "Number of anti-aliasing samples";
ConstString KEY_RENDER_SCALE = "Render scale percentage";
ConstString KEY_PROXY_CONNECTION_STATUS = "Proxy connection status";
ConstString KEY_PROXY_LISTENS_ON_ANY_INTERFACE = "Proxy listens on any interface";
ConstString KEY_RELATIVE_PATH_ACCEPTANCE = "relative path acceptance";
ConstString KEY_RESOURCES_DIRECTORY = "canvas.resourcesDir";
ConstString KEY_MUME_REMOTE_PORT = "Remote port number";
ConstString KEY_REMEMBER_LOGIN = "remember login";
ConstString KEY_ROOM_CREATION_PENALTY = "room creation penalty";
ConstString KEY_ROOM_DARK_COLOR = "Room dark color";
ConstString KEY_ROOM_DARK_LIT_COLOR = "Room dark lit color";
ConstString KEY_ROOM_DESC_ANSI_COLOR = "Room desc ansi color";
ConstString KEY_ROOM_MATCHING_TOLERANCE = "room matching tolerance";
ConstString KEY_ROOM_NAME_ANSI_COLOR = "Room name ansi color";
ConstString KEY_ROWS = "Rows";
ConstString KEY_WEBSOCKET_FALLBACK = "WebSocket fallback";
// This replaces "TLS encryption", which had no effect for a while and used to allow falling back
// to plain text automatically, so its old value is ignored on purpose.
ConstString KEY_REQUIRE_ENCRYPTION = "Require encryption";
ConstString KEY_REQUIRE_VERIFIED = "Require verified server";
ConstString KEY_RUN_FIRST_TIME = "Run first time";
ConstString KEY_SERVER_NAME = "Server name";
ConstString KEY_SHOW_HIDDEN_EXIT_FLAGS = "Show hidden exit flags";
ConstString KEY_SHOW_NOTES = "Show notes";
ConstString KEY_SHOW_UNSAVED_CHANGES = "Show unsaved changes";
ConstString KEY_SHOW_MISSING_MAP_ID = "Show missing map id";
ConstString KEY_TAB_COMPLETION_DICTIONARY_SIZE = "Tab completion dictionary size";
ConstString KEY_THEME = "Theme";
ConstString KEY_USE_INTERNAL_EDITOR = "Use internal editor";
ConstString KEY_USE_TRILINEAR_FILTERING = "Use trilinear filtering";
ConstString KEY_WEATHER_ATMOSPHERE_INTENSITY = "weather.atmosphereIntensity";
ConstString KEY_WEATHER_PRECIPITATION_INTENSITY = "weather.precipitationIntensity";
ConstString KEY_MAP_FONT_FAMILY = "Map font family";
ConstString KEY_MAP_FONT_SIZE = "Map font point size";
ConstString KEY_WEATHER_TIME_OF_DAY_INTENSITY = "weather.todIntensity";
ConstString KEY_SEASONAL_TILESET = "canvas.seasonalTileset";
ConstString KEY_WINDOW_GEOMETRY = "Window Geometry";
ConstString KEY_WINDOW_STATE = "Window State";
ConstString KEY_WINDOW_STATE_COMPACT = "Window State Compact";
ConstString KEY_BELL_AUDIBLE = "Bell audible";
ConstString KEY_BELL_VISUAL = "Bell visual";
ConstString KEY_USE_COMMAND_SEPARATOR = "Use command separator";
ConstString KEY_COMMAND_SEPARATOR = "Command separator";

void Settings::tryCopyOldSettings()
{
    QSettings sNew(SETTINGS_ORGANIZATION, SETTINGS_APPLICATION);
    if (!sNew.allKeys().contains(SETTINGS_FIRST_TIME_KEY)) {
        const QSettings sOld(OLD_SETTINGS_ORGANIZATION, SETTINGS_APPLICATION);
        if (!sOld.allKeys().isEmpty()) {
            qInfo() << "Copying old config" << sOld.fileName() << "to" << sNew.fileName() << "...";
            for (const QString &key : sOld.allKeys()) {
                sNew.setValue(key, sOld.value(key));
            }
        }
    }
    // News 2340, changing domain from fire.pvv.org to mume.org:
    sNew.beginGroup(GRP_CONNECTION);
    if (sNew.value(KEY_SERVER_NAME, "").toString().contains("pvv.org")) {
        sNew.setValue(KEY_SERVER_NAME, "mume.org");
    }
    sNew.endGroup();
}

NODISCARD static bool isValidAnsi(const QString &input)
{
    static constexpr const auto MAX = static_cast<uint32_t>(std::numeric_limits<uint8_t>::max());

    if (!input.startsWith("[") || !input.endsWith("m")) {
        return false;
    }

    for (const auto &part : input.mid(1, input.length() - 2).split(";")) {
        for (const QChar c : part) {
            if (!c.isDigit()) {
                return false;
            }
        }
        bool ok = false;
        const auto n = part.toUInt(&ok, 10);
        if (!ok || n > MAX) {
            return false;
        }
    }

    return true;
}

NODISCARD static bool isValidMapMode(const MapModeEnum mode)
{
    switch (mode) {
    case MapModeEnum::PLAY:
    case MapModeEnum::MAP:
    case MapModeEnum::OFFLINE:
        return true;
    }
    return false;
}

NODISCARD static bool isValidTheme(const ThemeEnum theme)
{
    switch (theme) {
    case ThemeEnum::System:
    case ThemeEnum::Dark:
    case ThemeEnum::Light:
        return true;
    }
    return false;
}

NODISCARD static bool isValidCharacterEncoding(const CharacterEncodingEnum encoding)
{
    switch (encoding) {
    case CharacterEncodingEnum::ASCII:
    case CharacterEncodingEnum::LATIN1:
    case CharacterEncodingEnum::UTF8:
        return true;
    }
    return false;
}

NODISCARD static bool isValidAutoLoggerState(const AutoLoggerEnum strategy)
{
    switch (strategy) {
    case AutoLoggerEnum::DeleteDays:
    case AutoLoggerEnum::DeleteSize:
    case AutoLoggerEnum::KeepForever:
        return true;
    }
    return false;
}

NODISCARD static QString sanitizeAnsi(const QString &input, const QString &defaultValue)
{
    assert(isValidAnsi(defaultValue));
    if (isValidAnsi(input)) {
        return input;
    }

    if (!input.isEmpty()) {
        qWarning() << "invalid ansi code: " << input;
    }

    return defaultValue;
}

NODISCARD static MapModeEnum sanitizeMapMode(const uint32_t input)
{
    const auto mode = static_cast<MapModeEnum>(input);
    if (isValidMapMode(mode)) {
        return mode;
    }

    qWarning() << "invalid MapMode:" << input;
    return MapModeEnum::PLAY;
}

NODISCARD static bool isValidGameClient(const GameClientEnum client)
{
    switch (client) {
    case GameClientEnum::ASK:
    case GameClientEnum::BUILT_IN:
    case GameClientEnum::EXTERNAL:
        return true;
    }
    return false;
}

NODISCARD static GameClientEnum sanitizeGameClient(const uint32_t input)
{
    const auto client = static_cast<GameClientEnum>(input);
    if (isValidGameClient(client)) {
        return client;
    }

    qWarning() << "invalid GameClient:" << input;
    return GameClientEnum::ASK;
}

NODISCARD static ChannelTagEnum sanitizeChannelTag(const uint32_t input)
{
    const auto tag = static_cast<ChannelTagEnum>(input);
    switch (tag) {
    case ChannelTagEnum::FULL:
    case ChannelTagEnum::SHORT:
    case ChannelTagEnum::NONE:
        return tag;
    }

    qWarning() << "invalid ChannelTagEnum:" << input;
    return ChannelTagEnum::FULL;
}

NODISCARD static ChannelColorsEnum sanitizeChannelColors(const uint32_t input)
{
    const auto colors = static_cast<ChannelColorsEnum>(input);
    switch (colors) {
    case ChannelColorsEnum::MUME:
    case ChannelColorsEnum::WOW:
    case ChannelColorsEnum::NONE:
        return colors;
    }

    qWarning() << "invalid ChannelColorsEnum:" << input;
    return ChannelColorsEnum::MUME;
}

NODISCARD static ChannelNameEnum sanitizeChannelNames(const uint32_t input)
{
    const auto names = static_cast<ChannelNameEnum>(input);
    switch (names) {
    case ChannelNameEnum::COMMAND:
    case ChannelNameEnum::CAPTION:
        return names;
    }

    qWarning() << "invalid ChannelNameEnum:" << input;
    return ChannelNameEnum::COMMAND;
}

NODISCARD static ThemeEnum sanitizeTheme(const uint32_t input)
{
    const auto theme = static_cast<ThemeEnum>(input);
    if (isValidTheme(theme)) {
        return theme;
    }

    qWarning() << "invalid ThemeEnum:" << input;
    return ThemeEnum::System;
}

NODISCARD static CharacterEncodingEnum sanitizeCharacterEncoding(const uint32_t input)
{
    const auto encoding = static_cast<CharacterEncodingEnum>(input);
    if (isValidCharacterEncoding(encoding)) {
        return encoding;
    }

    qWarning() << "invalid CharacterEncodingEnum:" << input;
    return CharacterEncodingEnum::UTF8;
}

NODISCARD static AutoLoggerEnum sanitizeAutoLoggerState(const int input)
{
    const auto state = static_cast<AutoLoggerEnum>(input);
    if (isValidAutoLoggerState(state)) {
        return state;
    }

    qWarning() << "invalid AutoLoggerEnum:" << input;
    return AutoLoggerEnum::DeleteDays;
}

NODISCARD static SeasonalTilesetEnum sanitizeSeasonalTileset(const int input)
{
    switch (input) {
    case static_cast<int>(SeasonalTilesetEnum::Auto):
    case static_cast<int>(SeasonalTilesetEnum::Off):
    case static_cast<int>(SeasonalTilesetEnum::Spring):
    case static_cast<int>(SeasonalTilesetEnum::Summer):
    case static_cast<int>(SeasonalTilesetEnum::Autumn):
    case static_cast<int>(SeasonalTilesetEnum::Winter):
        return static_cast<SeasonalTilesetEnum>(input);
    default:
        qWarning() << "invalid SeasonalTilesetEnum:" << input;
        return SeasonalTilesetEnum::Auto;
    }
}

NODISCARD static uint16_t sanitizeUint16(const int input, const uint16_t defaultValue)
{
    static constexpr const auto MIN = static_cast<int>(std::numeric_limits<uint16_t>::min());
    static constexpr const auto MAX = static_cast<int>(std::numeric_limits<uint16_t>::max());

    if (isClamped(input, MIN, MAX)) {
        return static_cast<uint16_t>(input);
    }

    qWarning() << "invalid uint16: " << input;
    return defaultValue;
}

#define GROUP_CALLBACK(callback, name, ref) \
    do { \
        conf.beginGroup(name); \
        ref.callback(conf); \
        conf.endGroup(); \
    } while (false)

#define FOREACH_CONFIG_GROUP(callback) \
    do { \
        GROUP_CALLBACK(callback, GRP_GENERAL, general); \
        GROUP_CALLBACK(callback, GRP_CONNECTION, connection); \
        GROUP_CALLBACK(callback, GRP_CANVAS, canvas); \
        GROUP_CALLBACK(callback, GRP_ACCOUNT, account); \
        GROUP_CALLBACK(callback, GRP_AUTO_LOAD_WORLD, autoLoad); \
        GROUP_CALLBACK(callback, GRP_AUTO_LOG, autoLog); \
        GROUP_CALLBACK(callback, GRP_PARSER, parser); \
        GROUP_CALLBACK(callback, GRP_MUME_CLIENT_PROTOCOL, mumeClientProtocol); \
        GROUP_CALLBACK(callback, GRP_MUME_NATIVE, mumeNative); \
        GROUP_CALLBACK(callback, GRP_PATH_MACHINE, pathMachine); \
        GROUP_CALLBACK(callback, GRP_GROUP_MANAGER, groupManager); \
        GROUP_CALLBACK(callback, GRP_MUME_CLOCK, mumeClock); \
        GROUP_CALLBACK(callback, GRP_ADVENTURE_PANEL, adventurePanel); \
        GROUP_CALLBACK(callback, GRP_COMMUNICATIONS_PANEL, communicationsPanel); \
        GROUP_CALLBACK(callback, GRP_AUDIO, audio); \
        GROUP_CALLBACK(callback, GRP_INTEGRATED_MUD_CLIENT, integratedClient); \
        GROUP_CALLBACK(callback, GRP_INFOMARKS_DIALOG, infomarksDialog); \
        GROUP_CALLBACK(callback, GRP_ROOMEDIT_DIALOG, roomEditDialog); \
        GROUP_CALLBACK(callback, GRP_ROOM_PANEL, roomPanel); \
        GROUP_CALLBACK(callback, GRP_FINDROOMS_DIALOG, findRoomsDialog); \
        GROUP_CALLBACK(callback, GRP_HOTKEYS, hotkeys); \
    } while (false)

void Configuration::read()
{
    if (IS_DEBUG_BUILD) {
        qDebug() << "Reading configuration.";
    }
    SETTINGS(conf);
    readFrom(conf);
}

void Configuration::write() const
{
    if (IS_DEBUG_BUILD) {
        qDebug() << "Writing configuration.";
    }
    SETTINGS(conf);
    writeTo(conf);
}

void Configuration::writeCommunicationsChannels() const
{
    SETTINGS(conf);
    conf.beginGroup(GRP_COMMUNICATIONS_PANEL);
    communicationsPanel.writeChannels(conf);
    conf.endGroup();
}

void Configuration::saveCommunicationsPanelChange(
    const std::function<void(CommunicationsPanelSettings &)> &apply) const
{
    SETTINGS(conf);
    conf.beginGroup(GRP_COMMUNICATIONS_PANEL);
    CommunicationsPanelSettings saved;
    saved.read(conf);
    apply(saved);
    saved.write(conf);
    conf.endGroup();
}

void Configuration::readFrom(QSettings &conf)
{
    // reset to defaults before reading colors that might override them
    colorSettings.resetToDefaults();

    FOREACH_CONFIG_GROUP(read);

    // This logic only runs once on a MMapper fresh install (or factory reset)
    // Subsequent MMapper starts will always read "firstRun" as false
    if (general.firstRun) {
        // New users get the 3D canvas but old users do not
        canvas.advanced.use3D.set(true);

        // New users get autologger turned on by default
        autoLog.autoLog = (CURRENT_PLATFORM != PlatformEnum::Wasm);

        hotkeys.resetToDefault();
    }

    assert(canvas.backgroundColor == colorSettings.BACKGROUND);
    assert(canvas.roomDarkColor == colorSettings.ROOM_DARK);
    assert(canvas.roomDarkLitColor == colorSettings.ROOM_NO_SUNDEATH);

    assert(colorSettings.TRANSPARENT.isInitialized()
           && colorSettings.TRANSPARENT.getColor().isTransparent());
    assert(colorSettings.BACKGROUND.isInitialized()
           && !colorSettings.BACKGROUND.getColor().isTransparent());
}

void Configuration::writeTo(QSettings &conf) const
{
    FOREACH_CONFIG_GROUP(write);
}

void Configuration::reset()
{
    {
        // Purge old organization settings first to prevent them from being migrated
        QSettings oldConf(OLD_SETTINGS_ORGANIZATION, SETTINGS_APPLICATION);
        oldConf.clear();
    }
    {
        // Purge new organization settings
        SETTINGS(conf);
        conf.clear();
    }

    // Reload defaults
    read();
}

#undef FOREACH_CONFIG_GROUP
#undef GROUP_CALLBACK

ConstString DEFAULT_MMAPPER_SUBDIR = "/MMapper";
ConstString DEFAULT_LOGS_SUBDIR = "/Logs";
ConstString DEFAULT_RESOURCES_SUBDIR = "/Resources";

NODISCARD static QString getDefaultDirectory()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).absolutePath();
}

void Configuration::GeneralSettings::read(const QSettings &conf)
{
    firstRun = conf.value(KEY_RUN_FIRST_TIME, true).toBool();
    /*
     * REVISIT: It's basically impossible to verify that this state is valid,
     * because we have no idea what it contains!
     *
     * This setting is inherently non-portable between OSes
     * (and possibly even window managers), so it doesn't belong here!
     *
     * If we're going to save it, then we should probably least checksum it
     * (or better yet sign it), and record the OS config, so that we won't
     * try to apply Windows settings to Mac, or Gnome settings to KDE, etc?
     */
    windowGeometry = conf.value(KEY_WINDOW_GEOMETRY).toByteArray();
    windowState = conf.value(KEY_WINDOW_STATE).toByteArray();
    windowStateCompact = conf.value(KEY_WINDOW_STATE_COMPACT).toByteArray();
    alwaysOnTop = conf.value(KEY_ALWAYS_ON_TOP, false).toBool();
    showStatusBar = conf.value(KEY_SHOW_STATUS_BAR, true).toBool();
    showScrollBars = conf.value(KEY_SHOW_SCROLL_BARS, true).toBool();
    showMenuBar = conf.value(KEY_SHOW_MENU_BAR, true).toBool();
    mapMode = sanitizeMapMode(
        conf.value(KEY_MAP_MODE, static_cast<uint32_t>(MapModeEnum::PLAY)).toUInt());
    gameClient = (CURRENT_PLATFORM == PlatformEnum::Wasm)
                     ? GameClientEnum::BUILT_IN
                     : sanitizeGameClient(
                           conf.value(KEY_GAME_CLIENT, static_cast<uint32_t>(GameClientEnum::ASK))
                               .toUInt());
    checkForUpdate = conf.value(KEY_CHECK_FOR_UPDATE, true).toBool();
    uiFontScale = std::clamp(conf.value(KEY_UI_FONT_SCALE, 1.0).toDouble(), 0.5, 3.0);
    characterEncoding = sanitizeCharacterEncoding(
        conf.value(KEY_CHARACTER_ENCODING, static_cast<uint32_t>(CharacterEncodingEnum::UTF8))
            .toUInt());
    m_theme = sanitizeTheme(
        conf.value(KEY_THEME, static_cast<uint32_t>(ThemeEnum::System)).toUInt());
}

void Configuration::ConnectionSettings::read(const QSettings &conf)
{
    static constexpr const int DEFAULT_PORT = 4242;

    remoteServerName = conf.value(KEY_SERVER_NAME, "mume.org").toString();
    remotePort = sanitizeUint16(conf.value(KEY_MUME_REMOTE_PORT, DEFAULT_PORT).toInt(),
                                static_cast<uint16_t>(DEFAULT_PORT));
    localPort = sanitizeUint16(conf.value(KEY_PROXY_LOCAL_PORT, DEFAULT_PORT).toInt(),
                               static_cast<uint16_t>(DEFAULT_PORT));
#ifndef Q_OS_WASM
    tlsEncryption = conf.value(KEY_REQUIRE_ENCRYPTION, true).toBool();
#else
    tlsEncryption = true;
#endif
    requireVerified = conf.value(KEY_REQUIRE_VERIFIED, true).toBool();
    webSocketUrl = conf.value(KEY_WEBSOCKET_FALLBACK, "").toString();
    proxyConnectionStatus = conf.value(KEY_PROXY_CONNECTION_STATUS, false).toBool();
    proxyListensOnAnyInterface = conf.value(KEY_PROXY_LISTENS_ON_ANY_INTERFACE, false).toBool();
}

// closest well-known color is "Outer Space"
static constexpr const std::string_view DEFAULT_BGCOLOR = "#2E3436";
// closest well-known color is "Dusty Gray"
static constexpr const std::string_view DEFAULT_DARK_COLOR = "#A19494";
// closest well-known color is "Cold Turkey"
static constexpr const std::string_view DEFAULT_NO_SUNDEATH_COLOR = "#D4C7C7";

void Configuration::CanvasSettings::read(const QSettings &conf)
{
    // REVISIT: Consider just using the "current" value of the named color object,
    // since we can assume they're initialized before the values are read.
    const auto lookupColor = [&conf](const char *const key, std::string_view def) {
        // NOTE: string_view isn't guaranteed to be null-terminated,
        // but wow... this is a complicated way of passing the exact same value.
        const auto qdef = QColor(QString(std::string{def}.c_str())).name();
        return Color(QColor(conf.value(key, qdef).toString()));
    };

    resourcesDirectory = conf.value(KEY_RESOURCES_DIRECTORY,
                                    getDefaultDirectory()
                                        .append(DEFAULT_MMAPPER_SUBDIR)
                                        .append(DEFAULT_RESOURCES_SUBDIR))
                             .toString();
    mapFontFamily.set(conf.value(KEY_MAP_FONT_FAMILY, mapFontFamily.get()).toString());
    mapFontPointSize.set(conf.value(KEY_MAP_FONT_SIZE, mapFontPointSize.get()).toInt());
    mapFontPointSize.clamp(6, 72);
    showMissingMapId.set(conf.value(KEY_SHOW_MISSING_MAP_ID, true).toBool());
    showUnsavedChanges.set(conf.value(KEY_SHOW_UNSAVED_CHANGES, true).toBool());
    showUnmappedExits.set(conf.value(KEY_DRAW_NOT_MAPPED_EXITS, true).toBool());
    drawUpperLayersTextured = conf.value(KEY_DRAW_UPPER_LAYERS_TEXTURED, false).toBool();
    drawDoorNames = conf.value(KEY_DRAW_DOOR_NAMES, true).toBool();
    backgroundColor = lookupColor(KEY_BACKGROUND_COLOR, DEFAULT_BGCOLOR);
    connectionNormalColor = lookupColor(KEY_CONNECTION_NORMAL_COLOR, Colors::white.toHex());
    roomDarkColor = lookupColor(KEY_ROOM_DARK_COLOR, DEFAULT_DARK_COLOR);
    roomDarkLitColor = lookupColor(KEY_ROOM_DARK_LIT_COLOR, DEFAULT_NO_SUNDEATH_COLOR);
    antialiasingSamples.set(conf.value(KEY_NUMBER_OF_ANTI_ALIASING_SAMPLES, 0).toInt());
    renderScale.set(std::clamp(conf.value(KEY_RENDER_SCALE, 100).toInt(), 25, 100));
    trilinearFiltering.set(conf.value(KEY_USE_TRILINEAR_FILTERING, true).toBool());
    advanced.use3D.set(conf.value(KEY_3D_CANVAS, false).toBool());
    advanced.autoTilt.set(conf.value(KEY_3D_AUTO_TILT, true).toBool());
    advanced.printPerfStats.set(conf.value(KEY_3D_PERFSTATS, IS_DEBUG_BUILD).toBool());
    advanced.maximumFps.set(conf.value(KEY_MAXIMUM_FPS, 60).toInt());
    advanced.fov.set(conf.value(KEY_3D_FOV, 765).toInt());
    advanced.verticalAngle.set(conf.value(KEY_3D_VERTICAL_ANGLE, 450).toInt());
    advanced.horizontalAngle.set(conf.value(KEY_3D_HORIZONTAL_ANGLE, 0).toInt());
    advanced.layerHeight.set(conf.value(KEY_3D_LAYER_HEIGHT, 15).toInt());

    weatherAtmosphereIntensity.set(conf.value(KEY_WEATHER_ATMOSPHERE_INTENSITY, 50).toInt());
    weatherPrecipitationIntensity.set(conf.value(KEY_WEATHER_PRECIPITATION_INTENSITY, 50).toInt());
    weatherTimeOfDayIntensity.set(conf.value(KEY_WEATHER_TIME_OF_DAY_INTENSITY, 50).toInt());
    seasonalTileset.set(sanitizeSeasonalTileset(
        conf.value(KEY_SEASONAL_TILESET, static_cast<int>(SeasonalTilesetEnum::Auto)).toInt()));

    weatherAtmosphereIntensity.clamp(0, 100);
    weatherPrecipitationIntensity.clamp(0, 100);
    weatherTimeOfDayIntensity.clamp(0, 100);
}

void Configuration::AccountSettings::read(const QSettings &conf)
{
    accountName = conf.value(KEY_ACCOUNT_NAME, "").toString();
    accountPassword = conf.value(KEY_ACCOUNT_PASSWORD, false).toBool();
    rememberLogin = NO_QTKEYCHAIN ? false : conf.value(KEY_REMEMBER_LOGIN, false).toBool();
}

void Configuration::AutoLoadSettings::read(const QSettings &conf)
{
    autoLoadMap = conf.value(KEY_AUTO_LOAD, true).toBool();
    fileName = conf.value(KEY_FILE_NAME, "").toString();
    lastMapDirectory = conf.value(KEY_LAST_MAP_LOAD_DIRECTORY,
                                  getDefaultDirectory().append(DEFAULT_MMAPPER_SUBDIR))
                           .toString();
}

void Configuration::AutoLogSettings::read(const QSettings &conf)
{
    autoLogDirectory = conf.value(KEY_AUTO_LOG_DIRECTORY,
                                  getDefaultDirectory()
                                      .append(DEFAULT_MMAPPER_SUBDIR)
                                      .append(DEFAULT_LOGS_SUBDIR))
                           .toString();
    autoLog = conf.value(KEY_AUTO_LOG, false).toBool();
    rotateWhenLogsReachBytes = conf.value(KEY_AUTO_LOG_ROTATE_SIZE_BYTES, 10 * 1000000)
                                   .toInt(); // 10 Megabytes
    askDelete = conf.value(KEY_AUTO_LOG_ASK_DELETE, false).toBool();
    cleanupStrategy = sanitizeAutoLoggerState(
        conf.value(KEY_AUTO_LOG_CLEANUP_STRATEGY, static_cast<int>(AutoLoggerEnum::DeleteDays))
            .toInt());
    deleteWhenLogsReachDays = conf.value(KEY_AUTO_LOG_DELETE_AFTER_DAYS, 30).toInt();
    deleteWhenLogsReachBytes = conf.value(KEY_AUTO_LOG_DELETE_AFTER_BYTES, 100 * 1000000).toInt();
}

void Configuration::ParserSettings::read(const QSettings &conf)
{
    static constexpr const char *const ANSI_GREEN = "[32m";
    static constexpr const char *const ANSI_RESET = "[0m";

    roomNameColor = sanitizeAnsi(conf.value(KEY_ROOM_NAME_ANSI_COLOR, ANSI_GREEN).toString(),
                                 QString(ANSI_GREEN));
    roomDescColor = sanitizeAnsi(conf.value(KEY_ROOM_DESC_ANSI_COLOR, ANSI_RESET).toString(),
                                 QString(ANSI_RESET));
    prefixChar = mmqt::toLatin1(
        conf.value(KEY_COMMAND_PREFIX_CHAR, QChar::fromLatin1(char_consts::C_UNDERSCORE)).toChar());
    encodeEmoji = conf.value(KEY_EMOJI_ENCODE, true).toBool();
    decodeEmoji = conf.value(KEY_EMOJI_DECODE, true).toBool();
}

void Configuration::MumeClientProtocolSettings::read(const QSettings &conf)
{
    internalRemoteEditor = conf.value(KEY_USE_INTERNAL_EDITOR, true).toBool();
    externalRemoteEditorCommand = conf.value(KEY_EXTERNAL_EDITOR_COMMAND, getPlatformEditor())
                                      .toString();
}

void Configuration::MumeNativeSettings::read(const QSettings &conf)
{
    emulatedExits = conf.value(KEY_EMULATED_EXITS, true).toBool();
    showHiddenExitFlags = conf.value(KEY_SHOW_HIDDEN_EXIT_FLAGS, true).toBool();
    showNotes = conf.value(KEY_SHOW_NOTES, true).toBool();
}

void Configuration::PathMachineSettings::read(const QSettings &conf)
{
    acceptBestRelative = conf.value(KEY_RELATIVE_PATH_ACCEPTANCE, 25).toDouble();
    acceptBestAbsolute = conf.value(KEY_ABSOLUTE_PATH_ACCEPTANCE, 6).toDouble();
    newRoomPenalty = conf.value(KEY_ROOM_CREATION_PENALTY, 5).toDouble();
    correctPositionBonus = conf.value(KEY_CORRECT_POSITION_BONUS, 5).toDouble();
    multipleConnectionsPenalty = conf.value(KEY_MULTIPLE_CONNECTIONS_PENALTY, 2.0).toDouble();
    maxPaths = utils::clampNonNegative(conf.value(KEY_MAXIMUM_NUMBER_OF_PATHS, 1000).toInt());
    matchingTolerance = utils::clampNonNegative(conf.value(KEY_ROOM_MATCHING_TOLERANCE, 8).toInt());
}

void Configuration::GroupManagerSettings::read(const QSettings &conf)
{
    color = QColor(conf.value(KEY_GROUP_YOUR_COLOR, "#FFFF00").toString());
    npcColor = QColor(conf.value(KEY_GROUP_NPC_COLOR, QColor(Qt::lightGray)).toString());
    npcColorOverride = conf.value(KEY_GROUP_NPC_COLOR_OVERRIDE, false).toBool();
    npcHide = conf.value(KEY_GROUP_NPC_HIDE, false).toBool();
    npcSortBottom = conf.value(KEY_GROUP_NPC_SORT_BOTTOM, false).toBool();
}

void Configuration::MumeClockSettings::read(const QSettings &conf)
{
    // NOTE: old values might be stored as int32
    startEpoch = conf.value(KEY_MUME_START_EPOCH, 1517443173).toLongLong();
    display = conf.value(KEY_DISPLAY_CLOCK, true).toBool();
}

void Configuration::AdventurePanelSettings::read(const QSettings &conf)
{
    m_displayXPStatus = conf.value(KEY_DISPLAY_XP_STATUS, true).toBool();
}

// Per-channel values are saved as "channel=value" lines, not as a QVariantMap: the debug
// build's _GLIBCXX_DEBUG changes the layout of the std::map inside QMap, so QSettings
// (built without it) crashes saving one. Channel names never contain '='.
NODISCARD static QStringList toChannelLines(const QHash<QString, QString> &values)
{
    QStringList lines;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        lines.append(it.key() + QChar('=') + it.value());
    }
    lines.sort(); // a stable order in the file
    return lines;
}

NODISCARD static QHash<QString, QString> fromChannelLines(const QStringList &lines)
{
    QHash<QString, QString> values;
    for (const QString &line : lines) {
        if (const auto equals = line.indexOf(QChar('=')); equals > 0) {
            values.insert(line.left(equals), line.mid(equals + 1));
        }
    }
    return values;
}

// A list per channel, as "channel=a,b" lines; the values never contain ','.
NODISCARD static QStringList toChannelListLines(const QHash<QString, QStringList> &lists)
{
    QHash<QString, QString> joined;
    for (auto it = lists.cbegin(); it != lists.cend(); ++it) {
        joined.insert(it.key(), it.value().join(QChar(',')));
    }
    return toChannelLines(joined);
}

NODISCARD static QHash<QString, QStringList> fromChannelListLines(const QStringList &lines)
{
    QHash<QString, QStringList> lists;
    const QHash<QString, QString> joined = fromChannelLines(lines);
    for (auto it = joined.cbegin(); it != joined.cend(); ++it) {
        if (QStringList list = it.value().split(QChar(','), Qt::SkipEmptyParts); !list.isEmpty()) {
            lists.insert(it.key(), list);
        }
    }
    return lists;
}

void Configuration::CommunicationsPanelSettings::read(const QSettings &conf)
{
    m_hiddenChannelTabs = conf.value(KEY_HIDDEN_CHANNEL_TABS, QStringList{}).toStringList();
    m_channelsHiddenFromAll = conf.value(KEY_CHANNELS_HIDDEN_FROM_ALL, QStringList{}).toStringList();
    m_showOwnChannelMessages = conf.value(KEY_SHOW_OWN_CHANNEL_MESSAGES, true).toBool();
    m_countUnreadMessages = conf.value(KEY_COUNT_UNREAD_MESSAGES, true).toBool();
    m_knownChannels = conf.value(KEY_KNOWN_CHANNELS, QStringList{}).toStringList();
    m_channelCommands = fromChannelLines(
        conf.value(KEY_CHANNEL_COMMANDS, QStringList{}).toStringList());
    m_channelCaptions = fromChannelLines(
        conf.value(KEY_CHANNEL_CAPTIONS, QStringList{}).toStringList());
    m_renamedChannels = fromChannelLines(
        conf.value(KEY_RENAMED_CHANNELS, QStringList{}).toStringList());
    m_channelNames = sanitizeChannelNames(
        conf.value(KEY_CHANNEL_NAMES, static_cast<uint32_t>(ChannelNameEnum::COMMAND)).toUInt());
    m_heardChannels = conf.value(KEY_HEARD_CHANNELS, QStringList{}).toStringList();
    m_heardTalkerTypes = fromChannelListLines(
        conf.value(KEY_HEARD_TALKER_TYPES, QStringList{}).toStringList());
    m_hiddenTalkerTypes = fromChannelListLines(
        conf.value(KEY_HIDDEN_TALKER_TYPES, QStringList{}).toStringList());
    m_channelTag = sanitizeChannelTag(
        conf.value(KEY_CHANNEL_TAGS, static_cast<uint32_t>(ChannelTagEnum::FULL)).toUInt());
    m_channelColors = sanitizeChannelColors(
        conf.value(KEY_CHANNEL_COLORS, static_cast<uint32_t>(ChannelColorsEnum::MUME)).toUInt());
    m_customChannelColors.clear();
    const QHash<QString, QString> customColors = fromChannelLines(
        conf.value(KEY_CUSTOM_CHANNEL_COLORS, QStringList{}).toStringList());
    for (auto it = customColors.cbegin(); it != customColors.cend(); ++it) {
        if (it.value().isEmpty() || isValidAnsi(it.value())) {
            m_customChannelColors.insert(it.key(), it.value());
        } else {
            qWarning() << "invalid ansi code: " << it.value();
        }
    }
    // e.g. "Cancel" in the preferences reads the saved settings back: update the panel
    m_changeMonitor.notifyAll();
}

void Configuration::AudioSettings::read(const QSettings &conf)
{
    m_unlocked = (CURRENT_PLATFORM == PlatformEnum::Wasm)
                     ? false
                     : conf.value(KEY_AUDIO_UNLOCKED, false).toBool();
    m_musicVolume = std::clamp(conf.value(KEY_MUSIC_VOLUME, 0).toInt(), 0, 100);
    m_soundVolume = std::clamp(conf.value(KEY_SOUND_VOLUME, 0).toInt(), 0, 100);
    m_outputDeviceId = conf.value(KEY_AUDIO_OUTPUT_DEVICE).toByteArray();
}

void Configuration::IntegratedMudClientSettings::read(const QSettings &conf)
{
    font = conf.value(KEY_FONT, "").toString();
    backgroundColor = conf.value(KEY_BACKGROUND_COLOR, QColor(Qt::black).name()).toString();
    foregroundColor = conf.value(KEY_FOREGROUND_COLOR, QColor(Qt::lightGray).name()).toString();
    static constexpr const char *const ANSI_YELLOW = "[33m";
    commandEchoColor = sanitizeAnsi(conf.value(KEY_COMMAND_ECHO_ANSI_COLOR, ANSI_YELLOW).toString(),
                                    QString(ANSI_YELLOW));
    columns = conf.value(KEY_COLUMNS, 80).toInt();
    rows = conf.value(KEY_ROWS, 24).toInt();
    linesOfScrollback = conf.value(KEY_LINES_OF_SCROLLBACK, 10000).toInt();
    linesOfInputHistory = conf.value(KEY_LINES_OF_INPUT_HISTORY, 100).toInt();
    tabCompletionDictionarySize = conf.value(KEY_TAB_COMPLETION_DICTIONARY_SIZE, 100).toInt();
    clearInputOnEnter = conf.value(KEY_CLEAR_INPUT_ON_ENTER, false).toBool();
    autoResizeTerminal = conf.value(KEY_AUTO_RESIZE_TERMINAL, true).toBool();
    linesOfPeekPreview = conf.value(KEY_LINES_OF_PEEK_PREVIEW, 7).toInt();
    audibleBell = conf.value(KEY_BELL_AUDIBLE, true).toBool();
    visualBell = conf.value(KEY_BELL_VISUAL, (CURRENT_PLATFORM == PlatformEnum::Wasm)).toBool();
    useCommandSeparator = conf.value(KEY_USE_COMMAND_SEPARATOR, false).toBool();
    commandSeparator = conf.value(KEY_COMMAND_SEPARATOR, QString(char_consts::C_SEMICOLON))
                           .toString();
}

void Configuration::RoomPanelSettings::read(const QSettings &conf)
{
    geometry = conf.value(KEY_WINDOW_GEOMETRY).toByteArray();
}

void Configuration::InfomarksDialog::read(const QSettings &conf)
{
    geometry = conf.value(KEY_WINDOW_GEOMETRY).toByteArray();
}

void Configuration::RoomEditDialog::read(const QSettings &conf)
{
    geometry = conf.value(KEY_WINDOW_GEOMETRY).toByteArray();
}

void Configuration::FindRoomsDialog::read(const QSettings &conf)
{
    geometry = conf.value(KEY_WINDOW_GEOMETRY).toByteArray();
}

void Configuration::GeneralSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_RUN_FIRST_TIME, false);
    conf.setValue(KEY_WINDOW_GEOMETRY, windowGeometry);
    conf.setValue(KEY_WINDOW_STATE, windowState);
    conf.setValue(KEY_WINDOW_STATE_COMPACT, windowStateCompact);
    conf.setValue(KEY_ALWAYS_ON_TOP, alwaysOnTop);
    conf.setValue(KEY_SHOW_STATUS_BAR, showStatusBar);
    conf.setValue(KEY_SHOW_SCROLL_BARS, showScrollBars);
    conf.setValue(KEY_SHOW_MENU_BAR, showMenuBar);
    conf.setValue(KEY_MAP_MODE, static_cast<uint32_t>(mapMode));
    conf.setValue(KEY_GAME_CLIENT, static_cast<uint32_t>(gameClient));
    conf.setValue(KEY_CHECK_FOR_UPDATE, checkForUpdate);
    conf.setValue(KEY_UI_FONT_SCALE, uiFontScale);
    conf.setValue(KEY_CHARACTER_ENCODING, static_cast<uint32_t>(characterEncoding));
    conf.setValue(KEY_THEME, static_cast<uint32_t>(m_theme));
}

void Configuration::ConnectionSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_SERVER_NAME, remoteServerName);
    conf.setValue(KEY_MUME_REMOTE_PORT, static_cast<int>(remotePort));
    conf.setValue(KEY_PROXY_LOCAL_PORT, static_cast<int>(localPort));
    conf.setValue(KEY_REQUIRE_ENCRYPTION, tlsEncryption);
    conf.setValue(KEY_REQUIRE_VERIFIED, requireVerified);
    conf.setValue(KEY_WEBSOCKET_FALLBACK, webSocketUrl);
    conf.setValue(KEY_PROXY_CONNECTION_STATUS, proxyConnectionStatus);
    conf.setValue(KEY_PROXY_LISTENS_ON_ANY_INTERFACE, proxyListensOnAnyInterface);
}

NODISCARD static auto getQColorName(const XNamedColor &color)
{
    return color.getColor().getQColor().name();
}

void Configuration::CanvasSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_RESOURCES_DIRECTORY, resourcesDirectory);
    conf.setValue(KEY_MAP_FONT_FAMILY, mapFontFamily.get());
    conf.setValue(KEY_MAP_FONT_SIZE, mapFontPointSize.get());
    conf.setValue(KEY_SHOW_MISSING_MAP_ID, showMissingMapId.get());
    conf.setValue(KEY_SHOW_UNSAVED_CHANGES, showUnsavedChanges.get());
    conf.setValue(KEY_DRAW_NOT_MAPPED_EXITS, showUnmappedExits.get());
    conf.setValue(KEY_DRAW_UPPER_LAYERS_TEXTURED, drawUpperLayersTextured);
    conf.setValue(KEY_DRAW_DOOR_NAMES, drawDoorNames);
    conf.setValue(KEY_BACKGROUND_COLOR, getQColorName(backgroundColor));
    conf.setValue(KEY_ROOM_DARK_COLOR, getQColorName(roomDarkColor));
    conf.setValue(KEY_ROOM_DARK_LIT_COLOR, getQColorName(roomDarkLitColor));
    conf.setValue(KEY_CONNECTION_NORMAL_COLOR, getQColorName(connectionNormalColor));
    conf.setValue(KEY_NUMBER_OF_ANTI_ALIASING_SAMPLES, antialiasingSamples.get());
    conf.setValue(KEY_RENDER_SCALE, renderScale.get());
    conf.setValue(KEY_USE_TRILINEAR_FILTERING, trilinearFiltering.get());
    conf.setValue(KEY_3D_CANVAS, advanced.use3D.get());
    conf.setValue(KEY_3D_AUTO_TILT, advanced.autoTilt.get());
    conf.setValue(KEY_3D_PERFSTATS, advanced.printPerfStats.get());
    conf.setValue(KEY_MAXIMUM_FPS, advanced.maximumFps.get());
    conf.setValue(KEY_3D_FOV, advanced.fov.get());
    conf.setValue(KEY_3D_VERTICAL_ANGLE, advanced.verticalAngle.get());
    conf.setValue(KEY_3D_HORIZONTAL_ANGLE, advanced.horizontalAngle.get());
    conf.setValue(KEY_3D_LAYER_HEIGHT, advanced.layerHeight.get());

    conf.setValue(KEY_WEATHER_ATMOSPHERE_INTENSITY, weatherAtmosphereIntensity.get());
    conf.setValue(KEY_WEATHER_PRECIPITATION_INTENSITY, weatherPrecipitationIntensity.get());
    conf.setValue(KEY_WEATHER_TIME_OF_DAY_INTENSITY, weatherTimeOfDayIntensity.get());
    conf.setValue(KEY_SEASONAL_TILESET, static_cast<int>(seasonalTileset.get()));
}

void Configuration::AccountSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_ACCOUNT_NAME, accountName);
    conf.setValue(KEY_ACCOUNT_PASSWORD, accountPassword);
    conf.setValue(KEY_REMEMBER_LOGIN, rememberLogin);
}

void Configuration::AutoLoadSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_AUTO_LOAD, autoLoadMap);
    conf.setValue(KEY_FILE_NAME, fileName);
    conf.setValue(KEY_LAST_MAP_LOAD_DIRECTORY, lastMapDirectory);
}

void Configuration::AutoLogSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_AUTO_LOG, autoLog);
    conf.setValue(KEY_AUTO_LOG_CLEANUP_STRATEGY, static_cast<int>(cleanupStrategy));
    conf.setValue(KEY_AUTO_LOG_DIRECTORY, autoLogDirectory);
    conf.setValue(KEY_AUTO_LOG_ROTATE_SIZE_BYTES, rotateWhenLogsReachBytes);
    conf.setValue(KEY_AUTO_LOG_ASK_DELETE, askDelete);
    conf.setValue(KEY_AUTO_LOG_DELETE_AFTER_DAYS, deleteWhenLogsReachDays);
    conf.setValue(KEY_AUTO_LOG_DELETE_AFTER_BYTES, deleteWhenLogsReachBytes);
}

void Configuration::ParserSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_ROOM_NAME_ANSI_COLOR, roomNameColor);
    conf.setValue(KEY_ROOM_DESC_ANSI_COLOR, roomDescColor);
    conf.setValue(KEY_COMMAND_PREFIX_CHAR, QChar::fromLatin1(prefixChar));
    conf.setValue(KEY_EMOJI_ENCODE, encodeEmoji);
    conf.setValue(KEY_EMOJI_DECODE, decodeEmoji);
}

void Configuration::MumeNativeSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_EMULATED_EXITS, emulatedExits);
    conf.setValue(KEY_SHOW_HIDDEN_EXIT_FLAGS, showHiddenExitFlags);
    conf.setValue(KEY_SHOW_NOTES, showNotes);
}

void Configuration::MumeClientProtocolSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_USE_INTERNAL_EDITOR, internalRemoteEditor);
    conf.setValue(KEY_EXTERNAL_EDITOR_COMMAND, externalRemoteEditorCommand);
}

void Configuration::PathMachineSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_RELATIVE_PATH_ACCEPTANCE, acceptBestRelative);
    conf.setValue(KEY_ABSOLUTE_PATH_ACCEPTANCE, acceptBestAbsolute);
    conf.setValue(KEY_ROOM_CREATION_PENALTY, newRoomPenalty);
    conf.setValue(KEY_CORRECT_POSITION_BONUS, correctPositionBonus);
    conf.setValue(KEY_MAXIMUM_NUMBER_OF_PATHS, utils::clampNonNegative(maxPaths));
    conf.setValue(KEY_ROOM_MATCHING_TOLERANCE, utils::clampNonNegative(matchingTolerance));
    conf.setValue(KEY_MULTIPLE_CONNECTIONS_PENALTY, multipleConnectionsPenalty);
}

void Configuration::GroupManagerSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_GROUP_YOUR_COLOR, color.name());
    conf.setValue(KEY_GROUP_NPC_COLOR, npcColor);
    conf.setValue(KEY_GROUP_NPC_COLOR_OVERRIDE, npcColorOverride);
    conf.setValue(KEY_GROUP_NPC_HIDE, npcHide);
    conf.setValue(KEY_GROUP_NPC_SORT_BOTTOM, npcSortBottom);
}

void Configuration::MumeClockSettings::write(QSettings &conf) const
{
    // Note: There's no QVariant(int64_t) constructor.
    conf.setValue(KEY_MUME_START_EPOCH, static_cast<qlonglong>(startEpoch));
    conf.setValue(KEY_DISPLAY_CLOCK, display);
}

void Configuration::AdventurePanelSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_DISPLAY_XP_STATUS, m_displayXPStatus);
}

// The settings save per-channel values as "channel=value" lines.
NODISCARD static bool isValidChannelName(const QString &name)
{
    return !name.isEmpty() && !name.contains(QChar('='));
}

bool Configuration::CommunicationsPanelSettings::rememberChannels(
    const std::vector<ChannelInfo> &channels)
{
    bool changed = false;
    const auto update =
        [&changed](QHash<QString, QString> &map, const QString &channel, const QString &value) {
            if (!value.isEmpty() && map.value(channel) != value) {
                map.insert(channel, value);
                changed = true;
            }
        };
    for (const ChannelInfo &info : channels) {
        if (!isValidChannelName(info.name)) {
            continue;
        }
        if (!m_knownChannels.contains(info.name)) {
            if (m_knownChannels.size() >= MAX_CHANNELS) {
                continue;
            }
            m_knownChannels.append(info.name);
            changed = true;
        }
        update(m_channelCommands, info.name, info.command);
        update(m_channelCaptions, info.name, info.caption);
    }
    if (changed) {
        m_changeMonitor.notifyAll();
    }
    return changed;
}

bool Configuration::CommunicationsPanelSettings::rememberHeardChannel(const QString &channel)
{
    if (isChannelHeard(channel) || !isValidChannelName(channel)) {
        return false;
    }
    if (!m_knownChannels.contains(channel)) {
        if (m_knownChannels.size() >= MAX_CHANNELS) {
            const auto silent = std::find_if(m_knownChannels.begin(),
                                             m_knownChannels.end(),
                                             [this](const QString &known) {
                                                 return !isChannelHeard(known);
                                             });
            if (silent == m_knownChannels.end()) {
                return false;
            }
            m_channelCommands.remove(*silent);
            m_channelCaptions.remove(*silent);
            m_knownChannels.erase(silent);
        }
        m_knownChannels.append(channel);
    }
    m_heardChannels.append(channel);
    m_changeMonitor.notifyAll();
    return true;
}

QString Configuration::CommunicationsPanelSettings::getChannelLabel(const QString &channel) const
{
    const QString renamed = m_renamedChannels.value(channel);
    return renamed.isEmpty() ? getDefaultChannelLabel(channel) : renamed;
}

QString Configuration::CommunicationsPanelSettings::getDefaultChannelLabel(
    const QString &channel) const
{
    const QString command = m_channelCommands.value(channel);
    const QString caption = m_channelCaptions.value(channel);
    const bool useCaption = (m_channelNames == ChannelNameEnum::CAPTION);
    const QString &preferred = useCaption ? caption : command;
    const QString &other = useCaption ? command : caption;
    if (!preferred.isEmpty()) {
        return preferred;
    }
    return other.isEmpty() ? channel : other;
}

void Configuration::CommunicationsPanelSettings::setChannelLabel(const QString &channel,
                                                                 const QString &label)
{
    const QString trimmed = label.trimmed();
    const bool rename = !trimmed.isEmpty() && trimmed != getDefaultChannelLabel(channel);
    if (rename ? (m_renamedChannels.value(channel) == trimmed)
               : !m_renamedChannels.contains(channel)) {
        return;
    }
    if (rename) {
        m_renamedChannels.insert(channel, trimmed);
    } else {
        m_renamedChannels.remove(channel);
    }
    m_changeMonitor.notifyAll();
}

void Configuration::CommunicationsPanelSettings::setListedIn(QHash<QString, QStringList> &map,
                                                             const QString &channel,
                                                             const QString &value,
                                                             const bool listed)
{
    QStringList list = map.value(channel);
    if (list.contains(value) == listed) {
        return;
    }
    if (listed) {
        list.append(value);
    } else {
        list.removeAll(value);
    }
    if (list.isEmpty()) {
        map.remove(channel);
    } else {
        map.insert(channel, list);
    }
    m_changeMonitor.notifyAll();
}

void Configuration::CommunicationsPanelSettings::writeChannels(QSettings &conf) const
{
    conf.setValue(KEY_KNOWN_CHANNELS, m_knownChannels);
    conf.setValue(KEY_CHANNEL_COMMANDS, toChannelLines(m_channelCommands));
    conf.setValue(KEY_CHANNEL_CAPTIONS, toChannelLines(m_channelCaptions));
    conf.setValue(KEY_HEARD_CHANNELS, m_heardChannels);
    conf.setValue(KEY_HEARD_TALKER_TYPES, toChannelListLines(m_heardTalkerTypes));
}

void Configuration::CommunicationsPanelSettings::write(QSettings &conf) const
{
    writeChannels(conf);
    conf.setValue(KEY_HIDDEN_CHANNEL_TABS, m_hiddenChannelTabs);
    conf.setValue(KEY_CHANNELS_HIDDEN_FROM_ALL, m_channelsHiddenFromAll);
    conf.setValue(KEY_SHOW_OWN_CHANNEL_MESSAGES, m_showOwnChannelMessages);
    conf.setValue(KEY_COUNT_UNREAD_MESSAGES, m_countUnreadMessages);
    conf.setValue(KEY_RENAMED_CHANNELS, toChannelLines(m_renamedChannels));
    conf.setValue(KEY_CHANNEL_NAMES, static_cast<uint32_t>(m_channelNames));
    conf.setValue(KEY_HIDDEN_TALKER_TYPES, toChannelListLines(m_hiddenTalkerTypes));
    conf.setValue(KEY_CHANNEL_TAGS, static_cast<uint32_t>(m_channelTag));
    conf.setValue(KEY_CHANNEL_COLORS, static_cast<uint32_t>(m_channelColors));
    conf.setValue(KEY_CUSTOM_CHANNEL_COLORS, toChannelLines(m_customChannelColors));
}

void Configuration::AudioSettings::write(QSettings &conf) const
{
    if constexpr (CURRENT_PLATFORM != PlatformEnum::Wasm) {
        conf.setValue(KEY_AUDIO_UNLOCKED, m_unlocked);
    }
    conf.setValue(KEY_MUSIC_VOLUME, m_musicVolume);
    conf.setValue(KEY_SOUND_VOLUME, m_soundVolume);
    conf.setValue(KEY_AUDIO_OUTPUT_DEVICE, m_outputDeviceId);
}

void Configuration::IntegratedMudClientSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_FONT, font);
    conf.setValue(KEY_BACKGROUND_COLOR, backgroundColor.name());
    conf.setValue(KEY_FOREGROUND_COLOR, foregroundColor.name());
    conf.setValue(KEY_COMMAND_ECHO_ANSI_COLOR, commandEchoColor);
    conf.setValue(KEY_COLUMNS, columns);
    conf.setValue(KEY_ROWS, rows);
    conf.setValue(KEY_LINES_OF_SCROLLBACK, linesOfScrollback);
    conf.setValue(KEY_LINES_OF_INPUT_HISTORY, linesOfInputHistory);
    conf.setValue(KEY_TAB_COMPLETION_DICTIONARY_SIZE, tabCompletionDictionarySize);
    conf.setValue(KEY_CLEAR_INPUT_ON_ENTER, clearInputOnEnter);
    conf.setValue(KEY_AUTO_RESIZE_TERMINAL, autoResizeTerminal);
    conf.setValue(KEY_LINES_OF_PEEK_PREVIEW, linesOfPeekPreview);
    conf.setValue(KEY_BELL_AUDIBLE, audibleBell);
    conf.setValue(KEY_BELL_VISUAL, visualBell);
    conf.setValue(KEY_USE_COMMAND_SEPARATOR, useCommandSeparator);
    conf.setValue(KEY_COMMAND_SEPARATOR, commandSeparator);
}

void Configuration::RoomPanelSettings::write(QSettings &conf) const
{
    conf.setValue(KEY_WINDOW_GEOMETRY, geometry);
}

void Configuration::InfomarksDialog::write(QSettings &conf) const
{
    conf.setValue(KEY_WINDOW_GEOMETRY, geometry);
}

void Configuration::RoomEditDialog::write(QSettings &conf) const
{
    conf.setValue(KEY_WINDOW_GEOMETRY, geometry);
}

void Configuration::FindRoomsDialog::write(QSettings &conf) const
{
    conf.setValue(KEY_WINDOW_GEOMETRY, geometry);
}

Configuration &setConfig()
{
    assert(g_config_enteredMain);
    assert(g_thread == std::this_thread::get_id());
    static Configuration conf;
    return conf;
}

const Configuration &getConfig()
{
    return setConfig();
}

void Configuration::NamedColorOptions::resetToDefaults()
{
    assert(Colors::black.getRGB() == 0 && Colors::black.getRGBA() != 0);
    static const auto fromHashHex = [](std::string_view sv) {
        assert(sv.length() == 7 && sv[0] == char_consts::C_POUND_SIGN);
        return Color::fromHex(sv.substr(1));
    };

    static const Color background = fromHashHex(DEFAULT_BGCOLOR);
    static const Color darkRoom = fromHashHex(DEFAULT_DARK_COLOR);
    static const Color noSundeath = fromHashHex(DEFAULT_NO_SUNDEATH_COLOR);
    static const Color road{140, 83, 58};     // closest well-known color is "Affair";
    static const Color special{204, 25, 204}; // closest well-known color is "Red Violet"
    static const Color noflee{123, 63, 0};    // closest well-known color is "Cinnamon"
    static const Color water{76, 216, 255};   // closest well-known color is "Malibu"

    BACKGROUND = background;
    CONNECTION_NORMAL = Colors::white;
    HIGHLIGHT_UNSAVED = Colors::cyan;
    HIGHLIGHT_TEMPORARY = Colors::red;
    HIGHLIGHT_NEEDS_SERVER_ID = Colors::yellow;
    INFOMARK_COMMENT = Colors::gray75;
    INFOMARK_HERB = Colors::green;
    INFOMARK_MOB = Colors::red;
    INFOMARK_OBJECT = Colors::yellow;
    INFOMARK_RIVER = water;
    INFOMARK_ROAD = road;
    ROOM_DARK = darkRoom;
    ROOM_NO_SUNDEATH = noSundeath;
    STREAM = water;
    TRANSPARENT = Color(0, 0, 0, 0);
    VERTICAL_COLOR_CLIMB = Colors::webGray;
    VERTICAL_COLOR_REGULAR_EXIT = Colors::white;
    WALL_COLOR_BUG_WALL_DOOR = Colors::red20;
    WALL_COLOR_CLIMB = Colors::gray70;
    WALL_COLOR_FALL_DAMAGE = Colors::cyan;
    WALL_COLOR_GUARDED = Colors::yellow;
    WALL_COLOR_NO_FLEE = noflee;
    WALL_COLOR_NO_MATCH = Colors::blue;
    WALL_COLOR_NOT_MAPPED = Colors::darkOrange1;
    WALL_COLOR_RANDOM = Colors::red;
    WALL_COLOR_REGULAR_EXIT = Colors::black;
    WALL_COLOR_SPECIAL = special;
}

Configuration::CanvasSettings::Advanced::Advanced()
{
    for (NamedConfig<bool> *const it : {&use3D, &autoTilt, &printPerfStats}) {
        const char *const name = it->getName().c_str();
        qInfo() << "Checking environment variable" << name;
        if (std::optional<bool> opt = utils::getEnvBool(name)) {
            const bool &val = opt.value();
            qInfo() << "Using value" << val << "from environment variable" << name;
            it->set(val);
        }
    }

    if ((false)) {
        for (const auto *it : {&fov, &verticalAngle, &horizontalAngle, &layerHeight}) {
            static_cast<void>(it);
        }
    }
}

void Configuration::CanvasSettings::Advanced::registerChangeCallback(
    const ChangeMonitor::Lifetime &lifetime, const ChangeMonitor::Function &callback)
{
    /* copied for each; consider changing this to be std::shared_ptr<Function> */
    use3D.registerChangeCallback(lifetime, callback);
    autoTilt.registerChangeCallback(lifetime, callback);
    printPerfStats.registerChangeCallback(lifetime, callback);
    maximumFps.registerChangeCallback(lifetime, callback);
    fov.registerChangeCallback(lifetime, callback);
    verticalAngle.registerChangeCallback(lifetime, callback);
    horizontalAngle.registerChangeCallback(lifetime, callback);
    layerHeight.registerChangeCallback(lifetime, callback);
}

void setEnteredMain()
{
    g_thread = std::this_thread::get_id();
    g_config_enteredMain = true;
}

void Configuration::ResolvedNamedColorOptions::setFrom(const NamedColorOptions &from)
{
#define X_CLONE(_id, _name) (this->_id) = (from._id).getColor();
    XFOREACH_NAMED_COLOR_OPTIONS(X_CLONE)
#undef X_CLONE
}

void Configuration::ResolvedCanvasNamedColorOptions::setFrom(const CanvasNamedColorOptions &from)
{
#define X_CLONE(_id, _name) (this->_id) = (from._id).getColor();
    XFOREACH_CANVAS_NAMED_COLOR_OPTIONS(X_CLONE)
#undef X_CLONE
}

const Configuration::ResolvedNamedColorOptions &getNamedColorOptions()
{
    assert(g_config_enteredMain);
    if (g_thread == std::this_thread::get_id()) {
        thread_local Configuration::ResolvedNamedColorOptions tl_res;
        tl_res.setFrom(getConfig().colorSettings);
        return tl_res;
    }

    return deref(tl_named_color_options);
}

const Configuration::ResolvedCanvasNamedColorOptions &getCanvasNamedColorOptions()
{
    assert(g_config_enteredMain);
    if (g_thread == std::this_thread::get_id()) {
        thread_local Configuration::ResolvedCanvasNamedColorOptions tl_res;
        tl_res.setFrom(getConfig().canvas);
        return tl_res;
    }

    return deref(tl_canvas_named_color_options);
}

ThreadLocalNamedColorRaii::ThreadLocalNamedColorRaii(
    SharedCanvasNamedColorOptions canvasNamedColorOptions, SharedNamedColorOptions namedColorOptions)
{
    assert(g_config_enteredMain);
    assert(g_thread != std::this_thread::get_id());
    tl_canvas_named_color_options = std::move(canvasNamedColorOptions);
    tl_named_color_options = std::move(namedColorOptions);
}

ThreadLocalNamedColorRaii::~ThreadLocalNamedColorRaii()
{
    tl_canvas_named_color_options.reset();
    tl_named_color_options.reset();
}
