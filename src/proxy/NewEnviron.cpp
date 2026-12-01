// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "NewEnviron.h"

#include <algorithm>

namespace new_environ {

NODISCARD static bool isType(const uint8_t c)
{
    return c == VAR || c == USERVAR;
}

std::vector<Variable> parseVariables(const QByteArray &list)
{
    std::vector<Variable> result;
    QByteArray *current = nullptr;

    for (qsizetype i = 0; i < list.size(); ++i) {
        auto c = static_cast<uint8_t>(list[i]);
        if (isType(c)) {
            result.push_back(Variable{c == USERVAR, {}, std::nullopt});
            current = &result.back().name;
        } else if (c == VAL) {
            if (result.empty()) {
                current = nullptr; // VAL without a preceding VAR; ignore
                continue;
            }
            current = &result.back().value.emplace();
        } else if (current != nullptr) {
            if (c == ESC && i + 1 < list.size()) {
                c = static_cast<uint8_t>(list[++i]);
            }
            current->append(static_cast<char>(c));
        }
    }
    return result;
}

void merge(std::vector<Variable> &into, const std::vector<Variable> &from)
{
    for (const auto &var : from) {
        const auto it = std::find_if(into.begin(), into.end(), [&var](const Variable &v) {
            return v.isUserVar == var.isUserVar && v.name == var.name;
        });
        if (it != into.end()) {
            *it = var;
        } else {
            into.push_back(var);
        }
    }
}

static void appendEscaped(QByteArray &out, const QByteArray &s)
{
    for (const char ch : s) {
        const auto c = static_cast<uint8_t>(ch);
        if (c == VAR || c == VAL || c == ESC || c == USERVAR) {
            out.append(static_cast<char>(ESC));
        }
        out.append(ch);
    }
}

QByteArray encode(const uint8_t cmd, const std::vector<Variable> &vars)
{
    QByteArray out;
    out.append(static_cast<char>(cmd));
    for (const auto &var : vars) {
        out.append(static_cast<char>(var.isUserVar ? USERVAR : VAR));
        appendEscaped(out, var.name);
        if (var.value) {
            out.append(static_cast<char>(VAL));
            appendEscaped(out, *var.value);
        }
    }
    return out;
}

QByteArray makeReply(const QByteArray &sendPayload, const std::vector<Variable> &known)
{
    const auto requested = parseVariables(sendPayload.mid(1));

    // A bare "SEND" requests everything.
    if (requested.empty()) {
        return encode(IS, known);
    }

    std::vector<Variable> reply;
    const auto add = [&reply](Variable var) {
        const bool seen = std::any_of(reply.begin(), reply.end(), [&var](const Variable &v) {
            return v.name == var.name;
        });
        if (!seen) {
            reply.push_back(std::move(var));
        }
    };

    for (const auto &req : requested) {
        if (req.name.isEmpty()) {
            // A VAR or USERVAR without a name requests all variables of that type.
            for (const auto &v : known) {
                if (v.isUserVar == req.isUserVar) {
                    add(v);
                }
            }
            continue;
        }

        // Match by name alone, since servers may not know whether a variable is a
        // VAR or a USERVAR; answer with the type that was asked for.
        const auto it = std::find_if(known.begin(), known.end(), [&req](const Variable &v) {
            return v.name == req.name;
        });
        add(Variable{req.isUserVar,
                     req.name,
                     it != known.end() ? it->value : std::optional<QByteArray>{}});
    }
    return encode(IS, reply);
}

} // namespace new_environ
