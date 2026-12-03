#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QDialog>
#include <QMap>
#include <QString>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

class PortraitPickerDialog final : public QDialog
{
private:
    QListWidget *m_portraitList = nullptr;
    QLineEdit *m_filter = nullptr;
    QLabel *m_preview = nullptr;
    QLabel *m_selectedName = nullptr;
    QPushButton *m_selectButton = nullptr;
    QString m_selectedPortrait;
    QString m_portraitToSelectAfterImport;
    bool m_useDefault = false;

    void updatePreview();
    void populatePortraits(const QMap<QString, QString> &availableFiles,
                           const QString &selectPortrait = QString());

public:
    ~PortraitPickerDialog() override;
    explicit PortraitPickerDialog(const QMap<QString, QString> &availableFiles,
                                  QWidget *parent = nullptr);

    const QString &selectedPortrait() const { return m_selectedPortrait; }
    bool useDefault() const { return m_useDefault; }
};
