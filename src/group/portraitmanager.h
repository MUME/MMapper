#ifndef PORTRAITMANAGER_H
#define PORTRAITMANAGER_H

#include "../opengl/OpenGLTypes.h" // MMTextureId forward-declared here

#include <memory>

#include <QFileSystemWatcher>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QTimer>
#include <QVector>

class MMTexture; // forward
class OpenGL;
using SharedMMTexture = std::shared_ptr<MMTexture>; // …

enum class NODISCARD PortraitImportResultEnum { IMPORTED, ALREADY_EXISTS, FAILED };

class NODISCARD_QOBJECT PortraitManager final : public QObject
{
    Q_OBJECT

public:
    explicit PortraitManager(QObject *parent = nullptr);
    ~PortraitManager() final;

    QPixmap getPortrait(const QString &key, bool bearForm = false);
    const QMap<QString, QString> &availableFiles() const { return m_availableFiles; }
    PortraitImportResultEnum importPortraitImage(const QString &sourcePath,
                                                 bool replaceExisting,
                                                 QString &portraitName,
                                                 QString &errorMessage);
    static QString overrideFor(const QString &displayName);
    static QString bearOverrideFor(const QString &displayName);
    static QString overrideKey(const QString &displayName);
    static void setOverride(bool bearForm, const QString &displayName, const QString &portraitName);
    MMTextureId textureIdFor(const QString &key, bool bearForm = false); // ← per-portrait cache
    MMTextureId uploadNow(const QString &key, bool bearForm, const QPixmap &px);
    SharedMMTexture textureById(MMTextureId id) const;
    void invalidateTextures();
    void processPendingTextureChanges(OpenGL &gl);

    static void cleanupOpenGLTexturesIfCreated(OpenGL &gl);

public slots:
    void slot_resourcesDirectoryChanged();

signals:
    void sig_portraitsChanged();

private:
    void scanDirectories();
    void scheduleDirectoryScan();
    void clearOpenGLTextures(OpenGL &gl);
    QPixmap loadPortrait(const QString &lookup);

    QMap<QString, QString> m_availableFiles;
    QFileSystemWatcher m_watcher;
    QTimer m_rescanTimer;
    mutable QMap<QString, QString> m_portraitPathCache;
    QPixmap m_fallbackPixmap;

    QHash<QString, MMTextureId> m_textureCache; // key → GL id
    QVector<SharedMMTexture> m_ownedTextures;   // keep textures alive
    bool m_pendingTextureChanges = false;
};

// sentinel
extern const QString kForceFallback;
PortraitManager &portraitManager();

#endif
