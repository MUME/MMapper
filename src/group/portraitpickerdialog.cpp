// SPDX-License-Identifier: GPL-2.0-or-later

#include "portraitpickerdialog.h"

#include "../global/ConfigConsts-Computed.h"
#include "../global/window_utils.h"
#include "portraitmanager.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QVBoxLayout>

namespace { // anonymous

// Non-blocking Yes/No question; callback is only called if the user picks Yes.
void askYesNo(QWidget *parent,
              const QString &title,
              const QString &text,
              std::function<void()> callback)
{
    auto *box = new QMessageBox(QMessageBox::Question,
                                title,
                                text,
                                QMessageBox::Yes | QMessageBox::No,
                                parent);
    box->setDefaultButton(QMessageBox::No);
    box->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(box, &QDialog::finished, box, [cb = std::move(callback)](int result) {
        if (result == QMessageBox::Yes) {
            cb();
        }
    });
    box->open();
}

} // namespace

PortraitPickerDialog::~PortraitPickerDialog() = default;

PortraitPickerDialog::PortraitPickerDialog(const QMap<QString, QString> &availableFiles,
                                           const bool bearMode,
                                           QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Choose Character Portrait"));
    resize(1040, 700);

    auto *layout = new QVBoxLayout(this);
    m_filter = new QLineEdit(this);
    m_filter->setPlaceholderText(tr("Filter portraits…"));
    m_filter->setClearButtonEnabled(true);
    layout->addWidget(m_filter);

    auto *contentLayout = new QHBoxLayout;
    m_portraitList = new QListWidget(this);
    m_portraitList->setViewMode(QListView::IconMode);
    m_portraitList->setFlow(QListView::LeftToRight);
    m_portraitList->setWrapping(true);
    m_portraitList->setResizeMode(QListView::Adjust);
    m_portraitList->setMovement(QListView::Static);
    m_portraitList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_portraitList->setIconSize(QSize(96, 96));
    m_portraitList->setGridSize(QSize(128, 140));
    m_portraitList->setWordWrap(true);
    contentLayout->addWidget(m_portraitList, 1);

    auto *previewLayout = new QVBoxLayout;
    m_preview = new QLabel(this);
    m_preview->setMinimumSize(220, 220);
    m_preview->setMaximumSize(220, 220);
    m_preview->setAlignment(Qt::AlignCenter);
    previewLayout->addWidget(m_preview, 0, Qt::AlignLeft);

    m_selectedName = new QLabel(this);
    m_selectedName->setWordWrap(true);
    previewLayout->addWidget(m_selectedName);

    auto *importButton = new QPushButton(tr("Import Portrait…"), this);
    auto *cancelButton = new QPushButton(tr("Cancel"), this);
    auto *selectButton = new QPushButton(tr("Select"), this);
    importButton->setMinimumHeight(44);
    cancelButton->setMinimumHeight(44);
    selectButton->setMinimumHeight(44);
    m_selectButton = selectButton;
    m_selectButton->setEnabled(false);
    previewLayout->addWidget(importButton);
    previewLayout->addWidget(cancelButton);
    previewLayout->addWidget(selectButton);
    previewLayout->addStretch(1);
    contentLayout->addLayout(previewLayout);
    layout->addLayout(contentLayout, 1);

    auto *bottomLayout = new QHBoxLayout;
    auto *defaultButton = new QPushButton(tr("Use Default"), this);
    bottomLayout->addWidget(defaultButton);
    bottomLayout->addStretch(1);
    m_defaultBearCheckBox = new QCheckBox(tr("Use as the default bear portrait for characters "
                                             "without their own"),
                                          this);
    m_defaultBearCheckBox->setVisible(bearMode);
    bottomLayout->addWidget(m_defaultBearCheckBox);
    layout->addLayout(bottomLayout);

    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString &text) {
        for (int i = 0; i < m_portraitList->count(); ++i) {
            auto *item = m_portraitList->item(i);
            const bool hidden = !item->text().contains(text, Qt::CaseInsensitive);
            item->setHidden(hidden);
            if (hidden && item->isSelected()) {
                m_portraitList->clearSelection();
            }
        }
    });
    connect(m_portraitList,
            &QListWidget::itemSelectionChanged,
            this,
            &PortraitPickerDialog::updatePreview);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    connect(selectButton, &QPushButton::clicked, this, [this]() {
        const auto selectedItems = m_portraitList->selectedItems();
        if (!selectedItems.isEmpty()) {
            m_result.portrait = selectedItems.first()->data(Qt::UserRole).toString();
            m_result.makeDefaultBear = m_defaultBearCheckBox->isChecked();
            accept();
        }
    });
    connect(defaultButton, &QPushButton::clicked, this, [this]() {
        m_result.useDefault = true;
        accept();
    });

    // wasm has no persistent resources directory to import into
    importButton->setVisible(CURRENT_PLATFORM != PlatformEnum::Wasm);
    connect(importButton, &QPushButton::clicked, this, &PortraitPickerDialog::startImport);

    connect(&portraitManager(), &PortraitManager::sig_portraitsChanged, this, [this]() {
        populatePortraits(portraitManager().availableFiles(), m_portraitToSelectAfterImport);
        m_portraitToSelectAfterImport.clear();
    });

    populatePortraits(availableFiles);
}

void PortraitPickerDialog::startImport()
{
    QSet<QString> uniquePatterns;
    for (const QByteArray &format : QImageReader::supportedImageFormats()) {
        uniquePatterns.insert(QStringLiteral("*.%1").arg(QString::fromLatin1(format)));
    }
    QStringList patterns = uniquePatterns.values();
    patterns.sort(Qt::CaseInsensitive);
    const QString fileFilter = patterns.isEmpty()
                                   ? tr("Image files (*)")
                                   : tr("Image files (%1)").arg(patterns.join(QLatin1Char(' ')));
    // NOTE: import is desktop-only, so the native file dialog is fine here.
    const QString sourcePath = QFileDialog::getOpenFileName(this,
                                                            tr("Import Portrait Image"),
                                                            QString(),
                                                            fileFilter);
    if (!sourcePath.isEmpty()) {
        importFile(sourcePath);
    }
}

void PortraitPickerDialog::importFile(const QString &sourcePath)
{
    const QString unreadable = tr("MMapper cannot read this image format, or the file is damaged.");

    QImageReader reader(sourcePath);
    if (!reader.canRead()) {
        mmqt::showWarning(this, tr("Cannot Read Image"), unreadable);
        return;
    }

    QSize imageSize = reader.size();
    if (!imageSize.isValid()) {
        const QImage image = reader.read();
        if (image.isNull()) {
            mmqt::showWarning(this, tr("Cannot Read Image"), unreadable);
            return;
        }
        imageSize = image.size();
    }

    if (imageSize.width() != imageSize.height()) {
        askYesNo(this,
                 tr("Image Is Not Square"),
                 tr("This image is %1 × %2 pixels. Portraits are displayed in a square, so "
                    "the image may appear stretched. Import it anyway?")
                     .arg(imageSize.width())
                     .arg(imageSize.height()),
                 [this, sourcePath]() { importFileConfirmed(sourcePath, false); });
        return;
    }
    importFileConfirmed(sourcePath, false);
}

void PortraitPickerDialog::importFileConfirmed(const QString &sourcePath, const bool replaceExisting)
{
    QString portraitName;
    QString errorMessage;
    const auto result = portraitManager().importPortraitImage(sourcePath,
                                                              replaceExisting,
                                                              portraitName,
                                                              errorMessage);
    switch (result) {
    case PortraitImportResultEnum::ALREADY_EXISTS:
        askYesNo(this,
                 tr("Replace Portrait Image?"),
                 tr("An image named %1 already exists in your portraits folder. Replace it?\n\n"
                    "Characters using this portrait will immediately display the updated image.")
                     .arg(QFileInfo(sourcePath).fileName()),
                 [this, sourcePath]() { importFileConfirmed(sourcePath, true); });
        return;
    case PortraitImportResultEnum::FAILED:
        mmqt::showWarning(this, tr("Image Import Failed"), errorMessage);
        return;
    case PortraitImportResultEnum::IMPORTED:
        break;
    }

    m_filter->clear();
    m_portraitToSelectAfterImport = portraitName;
}

void PortraitPickerDialog::showPicker(QWidget *const parent,
                                      const QString &title,
                                      const bool bearMode,
                                      std::function<void(const PortraitPickerResult &)> callback)
{
    auto *const dialog = new PortraitPickerDialog(portraitManager().availableFiles(),
                                                  bearMode,
                                                  parent);
    dialog->setWindowTitle(title);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, dialog, [dialog, cb = std::move(callback)]() {
        cb(dialog->getResult());
    });
    dialog->open();
}

void PortraitPickerDialog::populatePortraits(const QMap<QString, QString> &availableFiles,
                                             const QString &selectPortrait)
{
    m_portraitList->clear();
    QListWidgetItem *itemToSelect = nullptr;
    for (auto it = availableFiles.cbegin(); it != availableFiles.cend(); ++it) {
        const QFileInfo info(it.value());
        auto *item = new QListWidgetItem(QIcon(it.value()), info.fileName());
        item->setData(Qt::UserRole, info.completeBaseName());
        item->setTextAlignment(Qt::AlignHCenter);
        m_portraitList->addItem(item);
        if (info.completeBaseName() == selectPortrait) {
            itemToSelect = item;
        }
    }

    if (itemToSelect != nullptr) {
        m_portraitList->setCurrentItem(itemToSelect);
        itemToSelect->setSelected(true);
        m_portraitList->scrollToItem(itemToSelect);
    } else if (m_portraitList->count() == 0) {
        m_selectedName->setText(tr("No portrait images found."));
    } else {
        updatePreview();
    }
}

void PortraitPickerDialog::updatePreview()
{
    const auto selectedItems = m_portraitList->selectedItems();
    const bool hasSelection = !selectedItems.isEmpty();
    m_selectButton->setEnabled(hasSelection);
    if (!hasSelection) {
        m_preview->clear();
        m_selectedName->clear();
        m_result.portrait.clear();
        return;
    }

    const auto *item = selectedItems.first();
    const QString fileName = item->text();
    const QString portraitName = item->data(Qt::UserRole).toString();
    const QPixmap pixmap = item->icon().pixmap(m_preview->size());
    m_preview->setPixmap(
        pixmap.scaled(m_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    m_selectedName->setText(fileName);
    m_result.portrait = portraitName;
}
