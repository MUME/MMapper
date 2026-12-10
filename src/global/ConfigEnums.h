#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "macros.h"

#include <cstdint>

enum class NODISCARD AutoLoggerEnum { KeepForever, DeleteDays, DeleteSize };
// Default names of the Communications Panel's channel tabs: MUME's command ("narrate")
// or its caption ("Tales").
enum class NODISCARD ChannelNameEnum { COMMAND, CAPTION };
// How lines in the Communications Panel's "All" tab show their channel, e.g. "[tell]" or "[T]".
enum class NODISCARD ChannelTagEnum { FULL, SHORT, NONE };
// Preset colours of the Communications Panel's channels: MUME's default colours, World of
// Warcraft's chat colours, or none.
enum class NODISCARD ChannelColorsEnum { MUME, WOW, NONE };
enum class NODISCARD CharacterEncodingEnum { LATIN1 = 0, UTF8 = 1, ASCII = 2 };
enum class NODISCARD EnvironmentEnum { Unknown, Env32Bit, Env64Bit };
enum class NODISCARD MapModeEnum { PLAY, MAP, OFFLINE };
// How the game is played: the Client Panel asks each time, connects its
// built-in client right away, or waits for an external client on the proxy
// port. The web build has only the built-in client.
enum class NODISCARD GameClientEnum { ASK, BUILT_IN, EXTERNAL };
enum class NODISCARD ThemeEnum { System, Dark, Light };
enum class NODISCARD SeasonalTilesetEnum : uint8_t {
    Auto = 0,
    Off,
    Spring,
    Summer,
    Autumn,
    Winter
};
enum class NODISCARD PackageEnum { Source, Deb, Dmg, Nsis, AppImage, AppX, Flatpak, Snap, Wasm };
enum class NODISCARD PlatformEnum { Unknown, Windows, Mac, Linux, Wasm };
