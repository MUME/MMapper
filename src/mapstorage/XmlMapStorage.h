#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2021 The MMapper Authors
// Author: Massimiliano Ghilardi <massimiliano.ghilardi@gmail.com> (Cosmos)
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/macros.h"
#include "../mapdata/mapdata.h"
#include "abstractmapstorage.h"

#include <memory>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <vector>

#include <QString>
#include <QtCore>

class QObject;
class QXmlStreamWriter;

/*! \brief MM2 export in XML format
 */
class NODISCARD_QOBJECT XmlMapStorage final : public AbstractMapStorage
{
    Q_OBJECT

public:
    XmlMapStorage() = delete;
    explicit XmlMapStorage(const AbstractMapStorage::Data &, QObject *parent);
    ~XmlMapStorage() final;

    static inline constexpr uint32_t LOAD_PROGRESS_MAX = 100;
    // Room text is validated/sanitized after parsing, in parallel; this holds the raw text.
    struct NODISCARD LoadedRoomStrings final
    {
        QString name;
        std::optional<QString> area;
        std::optional<QString> description;
        std::optional<QString> contents;
        std::optional<QString> note;
    };
    struct NODISCARD Loading final
    {
        RawMapLoadData result;
        std::vector<LoadedRoomStrings> roomStrings; // same order as result.rooms
        std::unordered_set<ExternalRoomId> loadedExternalRoomIds;
        std::unordered_set<ServerRoomId> loadedServerIds;
        uint64_t loadProgressDivisor = 1;
        uint32_t loadProgress = 0;
    };
    std::unique_ptr<Loading> m_loading;

    struct NODISCARD Saving final
    {
        const MapLoadData &map;
        Saving() = delete;
        explicit Saving(const MapLoadData &m)
            : map{m}
        {}
    };
    std::unique_ptr<Saving> m_saving;

private:
    NODISCARD bool virt_canLoad() const final { return true; }
    NODISCARD bool virt_canSave() const final { return true; }
    NODISCARD std::optional<RawMapLoadData> virt_loadData() final;
    NODISCARD bool virt_saveData(const MapLoadData &map) final;

    // ---------------- load map -------------------
    void loadWorld(QXmlStreamReader &stream);
    void loadMap(QXmlStreamReader &stream);
    void loadRoom(QXmlStreamReader &stream) const;
    NODISCARD static ExternalRoomId loadExternalRoomId(QXmlStreamReader &stream, QStringView idstr);
    NODISCARD static ServerRoomId loadServerRoomId(QXmlStreamReader &stream, QStringView idstr);
    NODISCARD static Coordinate loadCoordinate(QXmlStreamReader &stream);
    static void loadExit(QXmlStreamReader &stream, ExternalRawRoom::Exits &exitList);
    void loadMarker(QXmlStreamReader &stream) const;
    void loadNotifyProgress(QXmlStreamReader &stream);

    enum class NODISCARD RoomElementEnum : uint32_t {
        NONE /*  */ = 0,
        AREA /*   */ = 1 << 0,
        ALIGN /*   */ = 1 << 1,
        CONTENTS /**/ = 1 << 2,
        POSITION /**/ = 1 << 3,
        DESCRIPTION = 1 << 4,
        LIGHT /*   */ = 1 << 5,
        NOTE /*    */ = 1 << 6,
        PORTABLE /**/ = 1 << 7,
        RIDABLE /* */ = 1 << 8,
        SUNDEATH /**/ = 1 << 9,
        TERRAIN /* */ = 1 << 10,
    };

    template<concepts::IsEnum ENUM>
    NODISCARD static ENUM loadEnum(QXmlStreamReader &stream, const QStringView name);
    NODISCARD static QStringView loadStringView(QXmlStreamReader &stream, const QStringView name);

    static void skipXmlElement(QXmlStreamReader &stream);

    NORETURN
    static void throwError(QXmlStreamReader &stream, const QString &msg);

    template<typename... Args>
    NORETURN static void throwErrorFmt(QXmlStreamReader &stream,
                                       const QString &format,
                                       Args &&...args)
    {
        throwError(stream, format.arg(std::forward<Args>(args)...));
    }

    static void throwIfDuplicate(QXmlStreamReader &stream,
                                 RoomElementEnum &set,
                                 RoomElementEnum curr);

    // ---------------- save map -------------------
    void saveWorld(QXmlStreamWriter &stream);
    void saveRooms(QXmlStreamWriter &stream, const ImmRoomIdSet &roomList);
    static void saveRoom(QXmlStreamWriter &stream, const ExternalRawRoom &room);
    static void saveRoomLoadFlags(QXmlStreamWriter &stream, RoomLoadFlags fl);
    static void saveRoomMobFlags(QXmlStreamWriter &stream, RoomMobFlags fl);

    static void saveCoordinate(QXmlStreamWriter &stream, const QString &name, Coordinate pos);
    static void saveExit(QXmlStreamWriter &stream, const ExternalRawExit &e, ExitDirEnum dir);
    static void saveExitTo(QXmlStreamWriter &stream, const ExternalRawExit &e);
    static void saveExitFlags(QXmlStreamWriter &stream, ExitFlags fl);
    static void saveDoorFlags(QXmlStreamWriter &stream, DoorFlags fl);

    void saveMarkers(QXmlStreamWriter &stream, const InfomarkDb &marks);
    static void saveMarker(QXmlStreamWriter &stream, const RawInfomark &marker);

    static void saveXmlElement(QXmlStreamWriter &stream, const QString &name, const QString &value);
    static void saveXmlAttribute(QXmlStreamWriter &stream,
                                 const QString &name,
                                 const QString &value);

    // ---------------- misc -------------------
    void log(const QString &msg);
};
