#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <functional>

#include <QDialog>
#include <QMap>
#include <QString>

class PortraitManager;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

struct NODISCARD PortraitPickerResult final
{
    QString portrait;             // name of the chosen portrait, if any
    bool useDefault = false;      // the user asked for the built-in default
    bool makeDefaultBear = false; // also use the portrait as the default bear portrait
};

class NODISCARD_QOBJECT PortraitPickerDialog final : public QDialog
{
    Q_OBJECT

private:
    PortraitManager &m_portraits;
    QListWidget *m_portraitList = nullptr;
    QLineEdit *m_filter = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_selectedName = nullptr;
    QPushButton *m_selectButton = nullptr;
    QCheckBox *m_defaultBearCheckBox = nullptr;
    PortraitPickerResult m_result;
    QString m_portraitToSelectAfterImport;

    void updatePreview();
    void populatePortraits(const QMap<QString, QString> &availableFiles,
                           const QString &selectPortrait = QString());
    void startImport();
    void importFile(const QString &sourcePath);
    void importFileConfirmed(const QString &sourcePath, bool replaceExisting);

public:
    ~PortraitPickerDialog() final;
    explicit PortraitPickerDialog(PortraitManager &portraits,
                                  bool bearMode,
                                  QWidget *parent = nullptr);

    NODISCARD const PortraitPickerResult &getResult() const { return m_result; }

    // Non-blocking (never runs a nested event loop, which wasm doesn't have):
    // the dialog deletes itself when closed, and onAccepted is only called if
    // the user picks something. Like mmqt::showFontDialog().
    static void showPicker(PortraitManager &portraits,
                           QWidget *parent,
                           const QString &title,
                           bool bearMode,
                           std::function<void(const PortraitPickerResult &)> onAccepted);
};
