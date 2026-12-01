#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <cstdint>
#include <optional>
#include <vector>

#include <QByteArray>

// RFC 1572 NEW-ENVIRON, as used by the Mud New-Environ Standard (MNES).
//
// Payloads handled here are the subnegotiation contents following the option
// byte (i.e. starting with IS, SEND or INFO), without any IAC doubling.
namespace new_environ {

static constexpr uint8_t IS = 0;
static constexpr uint8_t SEND = 1;
static constexpr uint8_t INFO = 2;

static constexpr uint8_t VAR = 0;
static constexpr uint8_t VAL = 1;
static constexpr uint8_t ESC = 2;
static constexpr uint8_t USERVAR = 3;

struct NODISCARD Variable final
{
    bool isUserVar = false;
    QByteArray name;
    /// nullopt means the variable is undefined (no VAL)
    std::optional<QByteArray> value;
};

/// Parses the VAR/USERVAR list that follows the IS, SEND or INFO byte.
NODISCARD std::vector<Variable> parseVariables(const QByteArray &list);

/// Sets each variable of `from` in `into`, replacing one of the same name and type.
void merge(std::vector<Variable> &into, const std::vector<Variable> &from);

/// Encodes a payload beginning with `cmd` (IS, SEND or INFO).
NODISCARD QByteArray encode(uint8_t cmd, const std::vector<Variable> &vars);

/// Builds the IS reply to a SEND payload. A bare SEND asks for every variable,
/// and a VAR or USERVAR without a name for every variable of that type. Names
/// match regardless of type; unknown ones are reported as undefined.
NODISCARD QByteArray makeReply(const QByteArray &sendPayload, const std::vector<Variable> &known);

} // namespace new_environ
