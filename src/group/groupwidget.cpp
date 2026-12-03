// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "groupwidget.h"

#include "../configuration/configuration.h"
#include "../display/Filenames.h"
#include "../global/window_utils.h"
#include "../map/roomid.h"
#include "../mapdata/mapdata.h"
#include "../mapdata/roomselection.h"
#include "CGroupChar.h"
#include "enums.h"
#include "mmapper2group.h"
#include "portraitmanager.h"
#include "portraitpickerdialog.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <vector>

#include <QAction>
#include <QColorDialog>
#include <QDateTime>
#include <QDebug>
#include <QHeaderView>
#include <QIcon>
#include <QMenu>
#include <QMessageLogContext>
#include <QPainter>
#include <QString>
#include <QStringList>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>

namespace { // anonymous

class NODISCARD GroupImageCache final
{
private:
    using Key = std::pair<QString, bool>;
    std::map<std::pair<QString, bool>, QImage> m_images;

public:
    explicit GroupImageCache() = default;
    ~GroupImageCache() = default;
    DELETE_CTORS_AND_ASSIGN_OPS(GroupImageCache);

public:
    NODISCARD bool contains(const Key &key) const { return m_images.find(key) != m_images.end(); }
    NODISCARD QImage &getImage(const QString &filename, const bool invert)
    {
        const Key key{filename, invert};
        if (!contains(key)) {
            auto &&[it, added] = m_images.emplace(key, filename);
            if (!added) {
                std::abort();
            }
            QImage &image = it->second;
            if (invert) {
                image.invertPixels();
            }

            qInfo() << "created image" << filename << (invert ? "(inverted)" : "(regular)");
        }
        return m_images[key];
    }
};

NODISCARD static auto &getImage(const QString &filename, const bool invert)
{
    static GroupImageCache g_groupImageCache;

    // NOTE: Assumes we're single-threaded; otherwise we'd need a lock here.
    return g_groupImageCache.getImage(filename, invert);
}
} // namespace

void GroupStateData::paint(QPainter *const pPainter, const QRect &rect)
{
    auto &painter = deref(pPainter);

    painter.save();
    painter.translate(rect.x(), rect.y());
    m_height = rect.height();
    painter.scale(static_cast<double>(m_height),
                  static_cast<double>(m_height)); // Images are squares

    const bool invert = mmqt::textColor(m_color) == Qt::white;

    const auto drawOne = [&painter, invert](QString filename) -> void {
        painter.drawImage(QRect{0, 0, 1, 1}, getImage(filename, invert));
        painter.translate(1.0, 0.0);
    };

    if (m_position != CharacterPositionEnum::UNDEFINED) {
        drawOne(getIconFilename(m_position));
    }
    for (const CharacterAffectEnum affect : ALL_CHARACTER_AFFECTS) {
        if (m_affects.contains(affect)) {
            drawOne(getIconFilename(affect));
        }
    }
    painter.restore();
}

GroupDelegate::GroupDelegate(QObject *const parent)
    : QStyledItemDelegate(parent)
{}

GroupDelegate::~GroupDelegate() = default;

void GroupDelegate::paint(QPainter *const pPainter,
                          const QStyleOptionViewItem &option,
                          const QModelIndex &index) const
{
    auto &painter = deref(pPainter);

    const auto column = static_cast<ColumnTypeEnum>(index.column());
    const GroupModel *model = qobject_cast<const GroupModel *>(index.model());
    if (!model) {
        // Handle proxy model
        const auto *proxy = qobject_cast<const QSortFilterProxyModel *>(index.model());
        if (proxy) {
            model = qobject_cast<const GroupModel *>(proxy->sourceModel());
        }
    }

    SharedGroupChar character = nullptr;
    if (model) {
        const auto sourceIndex = (index.model() == model)
                                     ? index
                                     : qobject_cast<const QSortFilterProxyModel *>(index.model())
                                           ->mapToSource(index);
        character = model->getCharacter(sourceIndex.row());
    }

    if (!character) {
        QStyledItemDelegate::paint(pPainter, option, index);
        return;
    }

    const QRect rect = option.rect;
    const QColor charColor = character->getColor();

    if (column == ColumnTypeEnum::CHARACTER_PORTRAIT) {
        painter.fillRect(rect, charColor);
        if (option.state & QStyle::State_Selected) {
            QColor selectColor = option.palette.color(QPalette::Highlight);
            selectColor.setAlpha(60);
            painter.fillRect(rect, selectColor);
        }
        const QPixmap portrait = portraitManager()
                                     .getScaledPortrait(character->getName().toQString(),
                                                        character->isBearForm(),
                                                        std::min(rect.width(), rect.height()),
                                                        painter.device()->devicePixelRatioF());
        if (!portrait.isNull()) {
            const QSize sz = portrait.deviceIndependentSize().toSize();
            painter.drawPixmap(rect.x() + (rect.width() - sz.width()) / 2,
                               rect.y() + (rect.height() - sz.height()) / 2,
                               portrait);
        }
        return;
    }

    // Layer 0: Background
    painter.fillRect(rect, charColor);

    // Selection highlight (subtle overlay)
    if (option.state & QStyle::State_Selected) {
        QColor selectColor = option.palette.color(QPalette::Highlight);
        selectColor.setAlpha(60);
        painter.fillRect(rect, selectColor);
    }

    if (index.data().canConvert<GroupStateData>()) {
        GroupStateData stateData = qvariant_cast<GroupStateData>(index.data());
        const int contentWidth = stateData.getWidthForHeight(rect.height());
        const QRect centeredRect(rect.x() + (rect.width() - contentWidth) / 2,
                                 rect.y(),
                                 contentWidth,
                                 rect.height());
        stateData.paint(pPainter, centeredRect);
        return;
    }

    const QColor textColor = mmqt::textColor(charColor);

    if (column == ColumnTypeEnum::NAME || column == ColumnTypeEnum::ROOM_NAME) {
        painter.save();
        painter.setPen(textColor);
        painter.drawText(rect.adjusted(4, 0, 0, 0),
                         static_cast<int>(Qt::AlignVCenter | Qt::AlignLeft),
                         index.data(Qt::DisplayRole).toString());
        painter.restore();

    } else if (column == ColumnTypeEnum::HP || column == ColumnTypeEnum::MANA
               || column == ColumnTypeEnum::MOVES) {
        int cur = 0;
        int max = 0;
        QColor barColor;
        bool pulse = false;
        int pulseMin = 100;
        int pulseMax = 180;

        if (column == ColumnTypeEnum::HP) {
            cur = character->getHits();
            max = character->getMaxHits();
            const double pct = max > 0 ? static_cast<double>(cur) / max : 1.0;
            if (pct < 0.3) {
                barColor = QColor(0xFF, 0x55, 0x55); // Red
                pulse = true;
                pulseMax = 255;
            } else {
                barColor = QColor(0x50, 0xFA, 0x7B); // Green
            }
        } else if (column == ColumnTypeEnum::MANA) {
            cur = character->getMana();
            max = character->getMaxMana();
            if (max <= 0) {
                // Hidden State
                painter.save();
                painter.setPen(option.palette.color(QPalette::Text));
                painter.drawText(rect, Qt::AlignCenter, "--");
                painter.restore();
                return;
            }
            barColor = QColor(0x8B, 0xE9, 0xFD); // Cyan
        } else if (column == ColumnTypeEnum::MOVES) {
            cur = character->getMoves();
            max = character->getMaxMoves();
            barColor = QColor(0xFF, 0xB8, 0x6C); // Amber
            const double pct = max > 0 ? static_cast<double>(cur) / max : 1.0;
            if (pct < 0.15) {
                pulse = true;
            }
        }

        // Layer 2: The Bar (80% height, rounded 4px)
        const int barHeight = static_cast<int>(static_cast<double>(rect.height()) * 0.8);
        const int barY = rect.y() + (rect.height() - barHeight) / 2;
        const double pct = std::clamp(max > 0 ? static_cast<double>(cur) / max : 0.0, 0.0, 1.0);
        const int barWidth = static_cast<int>(static_cast<double>(std::max(0, rect.width() - 2))
                                              * pct);
        const QRect barRect(rect.x() + 1, barY, std::max(0, rect.width() - 2), barHeight);

        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);

        // Bar background and thin black border
        painter.setBrush(option.palette.color(QPalette::Window));
        painter.setPen(QPen(Qt::black, 1));
        painter.drawRoundedRect(barRect, 4.0, 4.0);

        // Bar foreground (the actual progress)
        if (barWidth > 0) {
            int alpha = 180;
            if (pulse) {
                // 1.5s cycle (1500ms)
                static constexpr const double PI = 3.14159265358979323846;
                const qint64 ms = QDateTime::currentMSecsSinceEpoch() % 1500;
                const double phase = (std::sin((static_cast<double>(ms) / 1500.0) * 2.0 * PI
                                               - PI / 2.0)
                                      + 1.0)
                                     / 2.0;
                alpha = pulseMin
                        + static_cast<int>(
                            std::round(static_cast<double>(pulseMax - pulseMin) * phase));
            }
            barColor.setAlpha(alpha);

            painter.setBrush(barColor);
            painter.setPen(Qt::NoPen);
            // Clip to progress width to keep the rounded corners of the container
            painter.setClipRect(rect.x() + 1, barY, barWidth, barHeight, Qt::IntersectClip);
            painter.drawRoundedRect(barRect, 4.0, 4.0);
        }
        painter.restore();

        // Layer 3: Text (Monospace, Centered)
        painter.save();
        QFont monoFont = option.font;
        monoFont.setFamily("DejaVu Sans Mono");
        monoFont.setStyleHint(QFont::Monospace);
        painter.setFont(monoFont);

        // Use text color appropriate for QPalette::Window (the bar container background)
        painter.setPen(mmqt::textColor(option.palette.color(QPalette::Window)));

        painter.drawText(rect,
                         static_cast<int>(Qt::AlignCenter),
                         index.data(Qt::DisplayRole).toString());
        painter.restore();
    } else {
        // Other columns
        painter.save();
        painter.setPen(textColor);
        painter.drawText(rect,
                         static_cast<int>(Qt::AlignCenter),
                         index.data(Qt::DisplayRole).toString());
        painter.restore();
    }
}

QSize GroupDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    if (index.data().canConvert<GroupStateData>()) {
        GroupStateData stateData = qvariant_cast<GroupStateData>(index.data());
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        const int rowHeight = std::max(getConfig().groupManager.portraitSize,
                                       option.fontMetrics.height() + 4);
        size.setWidth(size.width() / 2 + stateData.getWidthForHeight(rowHeight));
        return size;
    }

    const auto column = static_cast<ColumnTypeEnum>(index.column());
    if (column == ColumnTypeEnum::CHARACTER_PORTRAIT) {
        const int portraitSize = getConfig().groupManager.portraitSize;
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setWidth(std::max(size.width(), portraitSize));
        size.setHeight(std::max(size.height(), portraitSize));
        return size;
    }

    if (column == ColumnTypeEnum::HP || column == ColumnTypeEnum::MANA
        || column == ColumnTypeEnum::MOVES) {
        QFont monoFont = option.font;
        monoFont.setFamily("DejaVu Sans Mono");
        monoFont.setStyleHint(QFont::Monospace);
        const QFontMetrics fm(monoFont);

        const int textWidth = fm.horizontalAdvance(QStringLiteral("999 / 999"));
        return QSize(textWidth + 20, QStyledItemDelegate::sizeHint(option, index).height());
    }

    return QStyledItemDelegate::sizeHint(option, index);
}

GroupWidget::GroupWidget(Mmapper2Group *const group, MapData *const md, QWidget *const parent)
    : QWidget(parent)
    , m_group(group)
    , m_map(md)
{
    auto *layout = new QVBoxLayout(this);
    layout->setAlignment(Qt::AlignTop);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_table = new QTableView(this);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);

    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);

    m_model = new GroupModel(m_table);
    if (m_group) {
        m_model->setCharacters(m_group->selectAll());
    } else {
        m_model->setCharacters({});
    }

    m_proxyModel = new GroupProxyModel(m_table);
    m_proxyModel->setSourceModel(m_model);
    m_table->setModel(m_proxyModel);

    m_table->setDragEnabled(true);
    m_table->setAcceptDrops(true);
    m_table->setDragDropMode(QAbstractItemView::InternalMove);
    m_table->setDefaultDropAction(Qt::MoveAction);
    m_table->setDropIndicatorShown(true);

    m_table->setItemDelegate(new GroupDelegate(m_table));
    layout->addWidget(m_table);

    m_pulseTimer = new QTimer(this);
    connect(m_pulseTimer, &QTimer::timeout, m_table->viewport(), QOverload<>::of(&QWidget::update));

    // Minimize row height
    m_table->verticalHeader()->setDefaultSectionSize(
        m_table->verticalHeader()->minimumSectionSize());

    m_center = new QAction(QIcon(":/icons/roomfind.png"), tr("&Center"), this);
    connect(m_center, &QAction::triggered, this, [this]() {
        // Center map on the clicked character
        auto &character = deref(selectedCharacter);
        if (character.isYou()) {
            if (const auto &r = m_map->getCurrentRoom()) {
                const auto vec2 = r.getPosition().to_vec2() + glm::vec2{0.5f, 0.5f};
                emit sig_center(vec2); // connects to MapWindow
                return;
            }
        }
        const ServerRoomId srvId = character.getServerId();
        if (srvId != INVALID_SERVER_ROOMID) {
            if (const auto &r = m_map->findRoomHandle(srvId)) {
                const auto vec2 = r.getPosition().to_vec2() + glm::vec2{0.5f, 0.5f};
                emit sig_center(vec2); // connects to MapWindow
            }
        }
    });

    m_recolor = new QAction(QIcon(":/icons/group-recolor.png"), tr("&Recolor"), this);
    connect(m_recolor, &QAction::triggered, this, [this]() {
        auto &character = deref(selectedCharacter);
        const QColor newColor = QColorDialog::getColor(character.getColor(), this);
        if (newColor.isValid() && newColor != character.getColor()) {
            character.setColor(newColor);
            if (selectedCharacter->isYou()) {
                setConfig().groupManager.color = newColor;
            }
        }
    });

    m_setPortrait = new QAction(QIcon(":/icons/group-set-portrait.png"), tr("Set &Portrait…"), this);
    connect(m_setPortrait, &QAction::triggered, this, [this]() {
        if (!selectedCharacter) {
            return;
        }
        // NOTE: capture by value; selectedCharacter changes whenever the table is clicked,
        // and the picker doesn't block.
        const QString charName = selectedCharacter->getName().toQString();
        const bool bearForm = selectedCharacter->isYou() && selectedCharacter->isBearForm();
        PortraitPickerDialog::showPicker(this,
                                         bearForm
                                             ? tr("Choose bear-form portrait for %1").arg(charName)
                                             : tr("Choose portrait for %1").arg(charName),
                                         bearForm,
                                         [charName, bearForm](const PortraitPickerResult &result) {
                                             if (result.useDefault) {
                                                 PortraitManager::setOverride(bearForm,
                                                                              charName,
                                                                              kForceFallback);
                                             } else if (!result.portrait.isEmpty()) {
                                                 PortraitManager::setOverride(bearForm,
                                                                              charName,
                                                                              result.portrait);
                                                 if (result.makeDefaultBear) {
                                                     portraitManager().setDefaultBearPortrait(
                                                         result.portrait);
                                                 }
                                             }
                                         });
    });

    m_useDefaultPortrait = new QAction(QIcon(":/icons/group-clear-portrait.png"),
                                       tr("&Use default portrait"),
                                       this);
    connect(m_useDefaultPortrait, &QAction::triggered, this, [this]() {
        if (!selectedCharacter) {
            return;
        }
        const QString charName = selectedCharacter->getName().toQString();
        PortraitManager::setOverride(selectedCharacter->isYou() && selectedCharacter->isBearForm(),
                                     charName,
                                     kForceFallback);
    });

    connect(m_table, &QAbstractItemView::clicked, this, [this](const QModelIndex &proxyIndex) {
        if (!proxyIndex.isValid()) {
            return;
        }

        QModelIndex sourceIndex = m_proxyModel->mapToSource(proxyIndex);

        if (!sourceIndex.isValid()) {
            return;
        }

        selectedCharacter = deref(m_model).getCharacter(sourceIndex.row());
        if (selectedCharacter) {
            // Build Context menu
            m_center->setText(
                QString("&Center on %1").arg(selectedCharacter->getName().toQString()));
            m_recolor->setText(QString("&Recolor %1").arg(selectedCharacter->getName().toQString()));
            m_center->setDisabled(!selectedCharacter->isYou()
                                  && selectedCharacter->getServerId() == INVALID_SERVER_ROOMID);

            auto contextMenu = std::make_unique<QMenu>(tr("Context menu"), this);
            contextMenu->addAction(m_center);
            contextMenu->addAction(m_recolor);
            contextMenu->addAction(m_setPortrait);
            m_useDefaultPortrait->setText(selectedCharacter->isYou()
                                                  && selectedCharacter->isBearForm()
                                              ? tr("Use default bear portrait")
                                              : tr("Use default portrait"));
            contextMenu->addAction(m_useDefaultPortrait);
            mmqt::popupMenu(std::move(contextMenu), QCursor::pos());
        }
    });

    connect(m_group, &Mmapper2Group::sig_characterAdded, this, &GroupWidget::slot_onCharacterAdded);
    connect(m_group,
            &Mmapper2Group::sig_characterRemoved,
            this,
            &GroupWidget::slot_onCharacterRemoved);
    connect(m_group,
            &Mmapper2Group::sig_characterUpdated,
            this,
            &GroupWidget::slot_onCharacterUpdated);
    connect(m_group, &Mmapper2Group::sig_groupReset, this, &GroupWidget::slot_onGroupReset);
    connect(m_model, &GroupModel::sig_anyManaChanged, this, &GroupWidget::updateColumnVisibility);

    updateColumnVisibility();
    updatePortraitSizing();
    updatePulseTimer();
}

GroupWidget::~GroupWidget()
{
    m_pulseTimer->stop();
}

QSize GroupWidget::sizeHint() const
{
    int headerHeight = m_table->horizontalHeader()->height();
    int rowHeight = m_table->verticalHeader()->minimumSectionSize();
    int desiredHeight = headerHeight + rowHeight + (m_table->frameWidth() * 2);
    int preferredWidth = m_table->horizontalHeader()->length();
    return QSize(preferredWidth, desiredHeight);
}

void GroupWidget::updateColumnVisibility()
{
    // Hide unnecessary columns like mana if everyone is a zorc/troll
    m_table->setColumnHidden(static_cast<int>(ColumnTypeEnum::MANA), !deref(m_model).getAnyMana());

    const bool hide_portraits = !getConfig().groupManager.showPortraits;
    m_table->setColumnHidden(static_cast<int>(ColumnTypeEnum::CHARACTER_PORTRAIT), hide_portraits);
    m_table->viewport()->update();
}

void GroupWidget::updatePortraitSizing()
{
    const int portraitSize = getConfig().groupManager.portraitSize;
    m_table->setIconSize(QSize(portraitSize, portraitSize));
    m_table->verticalHeader()->setDefaultSectionSize(
        std::max(portraitSize, m_table->fontMetrics().height() + 4));
    m_table->resizeRowsToContents();
    m_table->resizeColumnToContents(static_cast<int>(ColumnTypeEnum::CHARACTER_PORTRAIT));
    m_table->resizeColumnToContents(static_cast<int>(ColumnTypeEnum::STATE));
    m_table->viewport()->update();
}

void GroupWidget::slot_groupSettingsChanged()
{
    updateColumnVisibility();
    updatePortraitSizing();
}

void GroupWidget::slot_portraitsChanged()
{
    // only the portrait column changes, so keep selection and drag state intact
    deref(m_model).refreshPortraits();
    m_table->viewport()->update();
}

void GroupWidget::updatePulseTimer()
{
    const auto needs_pulse = [this]() -> bool {
        for (const auto &character : deref(m_model).getCharacters()) {
            if (!character) {
                continue;
            }
            // HP pulse < 30%
            const int hp = character->getHits();
            const int maxHp = character->getMaxHits();
            if (maxHp > 0 && (static_cast<double>(hp) / maxHp) < 0.3) {
                return true;
            }
            // Moves pulse < 15%
            const int moves = character->getMoves();
            const int maxMoves = character->getMaxMoves();
            if (maxMoves > 0 && (static_cast<double>(moves) / maxMoves) < 0.15) {
                return true;
            }
        }
        return false;
    };

    if (needs_pulse()) {
        if (!m_pulseTimer->isActive()) {
            m_pulseTimer->start(50);
        }
    } else {
        if (m_pulseTimer->isActive()) {
            m_pulseTimer->stop();
        }
    }
}

void GroupWidget::slot_onCharacterAdded(SharedGroupChar character)
{
    assert(character);
    deref(m_model).insertCharacter(character);
    updatePortraitSizing();
    updatePulseTimer();
}

void GroupWidget::slot_onCharacterRemoved(const GroupId characterId)
{
    assert(characterId != INVALID_GROUPID);
    deref(m_model).removeCharacterById(characterId);
    updatePulseTimer();
}

void GroupWidget::slot_onCharacterUpdated(SharedGroupChar character)
{
    assert(character);
    deref(m_model).updateCharacter(character);
    updatePulseTimer();
}

void GroupWidget::slot_onGroupReset(const GroupVector &newCharacterList)
{
    deref(m_model).setCharacters(newCharacterList);
    updatePortraitSizing();
    updatePulseTimer();
}
