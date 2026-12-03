#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

// Pure (no config, GL, or filesystem) helpers for character portraits,
// so they can be unit tested on their own.

#include "../global/macros.h"

#include <QMap>
#include <QRegularExpression>
#include <QString>
#include <QVariantMap>

// Stored in a portrait override to mean "use the built-in fallback image".
inline const QString kForceFallback{QStringLiteral("__force_fallback__")};
// Looked up (case-insensitively) for the bear form when nothing else matches.
inline const QString kBuiltInBearPortrait{QStringLiteral("Bear-M")};

// Key used to store a per-character portrait choice in GroupConfig.
//
// QSettings keys are case-insensitive on some platforms, and a '/' would turn
// into a subgroup (which GroupConfig::read() silently drops), so normalize both.
NODISCARD inline QString portraitOverrideKey(const QString &displayName)
{
    QString key = displayName.trimmed().toLower();
    key.replace(QLatin1Char('/'), QLatin1Char('_'));
    key.replace(QLatin1Char('\\'), QLatin1Char('_'));
    return key;
}

// Key used to match a name against the portrait image files on disk
// (the file's base name goes through the same normalization).
NODISCARD inline QString normalizePortraitName(QString name)
{
    static const QRegularExpression nonWordReg(QStringLiteral("[^a-z0-9_]+"));
    name = name.toLower();
    name.replace(nonWordReg, QStringLiteral("_"));
    return name;
}

// Role URL for GroupModel::PortraitRole, following the state icons' scheme
// image://groupicons/<std|inv>/<kind>/<name>, with the (never inverted) "std" variant:
//   image://groupicons/std/<portrait|bear_portrait>/<portraitOverrideKey>
// NOTE: nothing in this repository serves these URLs yet; the QTableView-based
// GroupWidget draws portraits through PortraitManager::getScaledPortrait().
NODISCARD inline QString portraitUrl(const QString &displayName, const bool bearForm)
{
    return QStringLiteral("image://groupicons/std/%1/%2")
        .arg(bearForm ? QStringLiteral("bear_portrait") : QStringLiteral("portrait"),
             portraitOverrideKey(displayName));
}

struct NODISCARD PortraitChoice final
{
    QString path;         // image file to use; empty means use the built-in fallback
    bool missing = false; // a name was looked up but no image matched (worth a warning)
};

struct NODISCARD PortraitLookupData final
{
    const QVariantMap &overrides;     // keyed by portraitOverrideKey()
    const QVariantMap &bearOverrides; // keyed by portraitOverrideKey()
    const QString &defaultBear;
    const QMap<QString, QString> &available; // normalizePortraitName(file base name) -> path
};

// Fallback chain:
//   bear form: bear override -> default bear -> built-in Bear-M -> (normal chain)
//   normal:    override (or the character's own name) -> built-in fallback
NODISCARD inline PortraitChoice resolvePortrait(const PortraitLookupData &data,
                                                const QString &displayName,
                                                const bool bearForm)
{
    const auto find = [&data](const QString &name) -> QString {
        QString key = normalizePortraitName(name);
        if (key.isEmpty()) {
            key = QStringLiteral("blank_character");
        }
        return data.available.value(key);
    };

    const QString charKey = portraitOverrideKey(displayName);

    if (bearForm) {
        const QString bearOverride = data.bearOverrides.value(charKey).toString();
        if (!bearOverride.isEmpty() && bearOverride != kForceFallback) {
            if (const QString path = find(bearOverride); !path.isEmpty()) {
                return {path, false};
            }
        }
        if (!data.defaultBear.isEmpty()) {
            if (const QString path = find(data.defaultBear); !path.isEmpty()) {
                return {path, false};
            }
        }
        if (const QString path = find(kBuiltInBearPortrait); !path.isEmpty()) {
            return {path, false};
        }
        // keep the character visible even without any bear image
    }

    const QString override = data.overrides.value(charKey).toString();
    if (override == kForceFallback) {
        return {};
    }
    const QString lookup = override.isEmpty() ? displayName.trimmed() : override;
    if (const QString path = find(lookup); !path.isEmpty()) {
        return {path, false};
    }
    return {QString(), true};
}
