#include "portraitmanager.h"

#include "../configuration/configuration.h"
#include "../display/Filenames.h"
#include "../display/Textures.h"
#include "../opengl/OpenGL.h"
#include "../opengl/OpenGLTypes.h"
#include "PortraitKey.h"

#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QOpenGLContext>
#include <QPixmapCache>
#include <QSaveFile>
#include <QSet>

namespace {
PortraitManager *g_portraitManager = nullptr;
}

const QString kForceFallback(QStringLiteral("__force_fallback__"));

static QString normalizeKey(QString key)
{
    static const QRegularExpression nonWordReg(QStringLiteral("[^a-z0-9_]+"));

    key = key.toLower();
    key.replace(nonWordReg, QStringLiteral("_"));
    return key;
}

QString PortraitManager::overrideKey(const QString &displayName)
{
    return portraitOverrideKey(displayName);
}

QString PortraitManager::overrideFor(const QString &displayName)
{
    return getConfig().portraits.data().value(overrideKey(displayName)).toString();
}

QString PortraitManager::bearOverrideFor(const QString &displayName)
{
    return getConfig().bearPortraits.data().value(overrideKey(displayName)).toString();
}

void PortraitManager::setOverride(const bool bearForm,
                                  const QString &displayName,
                                  const QString &portraitName)
{
    // persisted immediately, like HotkeyManager, since config is otherwise only saved on exit
    GroupConfig &group = bearForm ? setConfig().bearPortraits : setConfig().portraits;
    QVariantMap data = group.data();
    data[overrideKey(displayName)] = portraitName;
    group.setData(std::move(data));
    getConfig().write();
}

static QString textureCacheKey(const QString &key, const bool bearForm)
{
    return QStringLiteral("%1:%2").arg(bearForm ? QStringLiteral("bear") : QStringLiteral("normal"),
                                       key);
}

static SharedMMTexture makeTextureFromPixmap(const QPixmap &px)
{
    const QImage img = px.toImage().mirrored().convertToFormat(QImage::Format_RGBA8888);

    auto mmtex = MMTexture::alloc(
        QOpenGLTexture::Target2DArray,
        [&img](QOpenGLTexture &tex) {
            tex.setFormat(QOpenGLTexture::TextureFormat::RGBA8_UNorm);
            tex.setSize(img.width(), img.height());
            tex.setLayers(1);
            tex.setMipLevels(1);
            tex.setWrapMode(QOpenGLTexture::WrapMode::MirroredRepeat);
            tex.setMinMagFilters(QOpenGLTexture::Filter::Linear, QOpenGLTexture::Filter::Linear);
            tex.allocateStorage(QOpenGLTexture::PixelFormat::RGBA, QOpenGLTexture::PixelType::UInt8);

            tex.setData(0,
                        0,
                        QOpenGLTexture::PixelFormat::RGBA,
                        QOpenGLTexture::PixelType::UInt8,
                        img.constBits());
        },
        /*forbidUpdates = */ true);

    const MMTextureId id = allocateTextureId();
    mmtex->setId(id);
    mmtex->setArrayPosition(MMTexArrayPosition{id, 0});

    return mmtex;
}

PortraitManager::PortraitManager(QObject *parent)
    : QObject(parent)
{
    g_portraitManager = this;
    scanDirectories();

    m_rescanTimer.setSingleShot(true);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        scheduleDirectoryScan();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        scheduleDirectoryScan();
    });
    connect(&m_rescanTimer, &QTimer::timeout, this, &PortraitManager::scanDirectories);
}

PortraitManager::~PortraitManager()
{
    if (g_portraitManager == this) {
        g_portraitManager = nullptr;
    }
}

void PortraitManager::scheduleDirectoryScan()
{
    m_rescanTimer.start(100);
}

void PortraitManager::slot_resourcesDirectoryChanged()
{
    scheduleDirectoryScan();
}

PortraitImportResultEnum PortraitManager::importPortraitImage(const QString &sourcePath,
                                                              const bool replaceExisting,
                                                              QString &portraitName,
                                                              QString &errorMessage)
{
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile()) {
        errorMessage = tr("The selected image file could not be found.");
        return PortraitImportResultEnum::FAILED;
    }

    const QString resourcesDirectory = getConfig().canvas.resourcesDirectory;
    if (resourcesDirectory.isEmpty()) {
        errorMessage = tr("No resource directory has been configured.");
        return PortraitImportResultEnum::FAILED;
    }

    const QString portraitsDirectory = QDir(resourcesDirectory).filePath(QStringLiteral("portraits"));
    if (!QDir().mkpath(portraitsDirectory)) {
        errorMessage = tr("The portraits folder could not be created:\n%1").arg(portraitsDirectory);
        return PortraitImportResultEnum::FAILED;
    }

    const QString destinationPath = QDir(portraitsDirectory).filePath(sourceInfo.fileName());
    const QFileInfo destinationInfo(destinationPath);
    portraitName = sourceInfo.completeBaseName();

    if (sourceInfo.canonicalFilePath() == destinationInfo.canonicalFilePath()) {
        scheduleDirectoryScan();
        return PortraitImportResultEnum::IMPORTED;
    }

    if (destinationInfo.exists() && !replaceExisting) {
        return PortraitImportResultEnum::ALREADY_EXISTS;
    }

    const auto existingPortrait = m_availableFiles.constFind(normalizeKey(portraitName));
    if (existingPortrait != m_availableFiles.cend()) {
        const QFileInfo existingInfo(existingPortrait.value());
        const QString existingPath = existingInfo.absoluteFilePath();
        const QString relativePath = QDir(portraitsDirectory).relativeFilePath(existingPath);
        const bool existingIsUserPortrait = relativePath != QStringLiteral("..")
                                            && !relativePath.startsWith(QStringLiteral("../"))
                                            && !QDir::isAbsolutePath(relativePath);
        if (existingIsUserPortrait
            && existingInfo.fileName().compare(sourceInfo.fileName(), Qt::CaseInsensitive) != 0) {
            errorMessage
                = tr("A portrait with the same selectable name already exists as %1. Rename the new "
                     "image or remove the existing file before importing it.")
                      .arg(existingInfo.fileName());
            return PortraitImportResultEnum::FAILED;
        }
    }

    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QIODevice::ReadOnly)) {
        errorMessage = tr("The selected image could not be read:\n%1").arg(sourceFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    QSaveFile destinationFile(destinationPath);
    if (!destinationFile.open(QIODevice::WriteOnly)) {
        errorMessage = tr("The image could not be saved to:\n%1\n%2")
                           .arg(destinationPath, destinationFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    while (!sourceFile.atEnd()) {
        const QByteArray chunk = sourceFile.read(64 * 1024);
        if (chunk.isEmpty()) {
            if (sourceFile.error() != QFileDevice::NoError) {
                errorMessage = tr("The selected image could not be read:\n%1")
                                   .arg(sourceFile.errorString());
                destinationFile.cancelWriting();
                return PortraitImportResultEnum::FAILED;
            }
            break;
        }
        if (destinationFile.write(chunk) != chunk.size()) {
            errorMessage = tr("The image could not be saved to:\n%1\n%2")
                               .arg(destinationPath, destinationFile.errorString());
            destinationFile.cancelWriting();
            return PortraitImportResultEnum::FAILED;
        }
    }

    if (!destinationFile.commit()) {
        errorMessage = tr("The image could not be saved to:\n%1\n%2")
                           .arg(destinationPath, destinationFile.errorString());
        return PortraitImportResultEnum::FAILED;
    }

    scheduleDirectoryScan();
    return PortraitImportResultEnum::IMPORTED;
}

void PortraitManager::scanDirectories()
{
    for (const QString &path : m_availableFiles) {
        QPixmapCache::remove(path);
    }
    for (const QString &path : m_portraitPathCache) {
        QPixmapCache::remove(path);
    }
    m_portraitPathCache.clear();
    m_availableFiles.clear();
    const QStringList watchedFiles = m_watcher.files();
    const QStringList watchedDirectories = m_watcher.directories();
    if (!watchedFiles.isEmpty()) {
        m_watcher.removePaths(watchedFiles);
    }
    if (!watchedDirectories.isEmpty()) {
        m_watcher.removePaths(watchedDirectories);
    }

    const QString userPortraitsDir = QDir(getConfig().canvas.resourcesDirectory)
                                         .filePath(QStringLiteral("portraits"));
    const QString assetPortraitsDir = QDir(getAssetsPath()).filePath(QStringLiteral("portraits"));

    const QList<QByteArray> supportedFormats = QImageReader::supportedImageFormats();
    const QSet<QByteArray> formats(supportedFormats.begin(), supportedFormats.end());

    // Scan from highest to lowest priority. The user's resource directory overrides
    // sideloaded assets, which override built-in Qt resources.
    const auto scanDirectory = [this, &formats](const QString &path, const bool watch) {
        if (path.isEmpty()) {
            return;
        }

        const QDir dir(path);
        if (!dir.exists()) {
            return;
        }

        if (watch) {
            m_watcher.addPath(path);
            QDirIterator directories(path,
                                     QDir::Dirs | QDir::NoDotAndDotDot,
                                     QDirIterator::Subdirectories);
            while (directories.hasNext()) {
                m_watcher.addPath(directories.next());
            }
        }

        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString filePath = it.next();
            const QFileInfo info(filePath);
            if (!formats.contains(info.suffix().toLower().toUtf8())) {
                continue;
            }

            const QString key = normalizeKey(info.completeBaseName());
            if (!key.isEmpty() && !m_availableFiles.contains(key)) {
                m_availableFiles.insert(key, filePath);
                if (watch) {
                    m_watcher.addPath(filePath);
                }
            }
        }
    };

    // Preserve the existing mod-first lookup, then fall back to packaged assets
    // and finally to any portrait images compiled into the Qt resource system.
    scanDirectory(userPortraitsDir, true);
    scanDirectory(assetPortraitsDir, false);
    scanDirectory(QStringLiteral(":/portraits"), false);

    if (!QDir(userPortraitsDir).exists()) {
        m_watcher.addPath(QFileInfo(userPortraitsDir).absolutePath());
    }

    m_pendingTextureChanges = true;
    emit sig_portraitsChanged();
}

QPixmap PortraitManager::loadPortrait(const QString &lookup)
{
    QString resolvedKey = normalizeKey(lookup);
    if (resolvedKey.isEmpty()) {
        resolvedKey = QStringLiteral("blank_character");
    }

    if (m_portraitPathCache.contains(resolvedKey)) {
        QString path = m_portraitPathCache[resolvedKey];
        QPixmap cached;
        if (QPixmapCache::find(path, &cached)) {
            return cached;
        }
        QPixmap pix;
        if (pix.load(path)) {
            QPixmapCache::insert(path, pix);
            return pix;
        }
        qWarning() << "PortraitManager: Cached path was invalid:" << path;
    }

    const auto availableIt = m_availableFiles.constFind(resolvedKey);
    if (availableIt != m_availableFiles.cend()) {
        const QString &path = availableIt.value();

        m_portraitPathCache[resolvedKey] = path;

        QPixmap cached;
        if (QPixmapCache::find(path, &cached)) {
            return cached;
        }

        QPixmap pix;
        if (pix.load(path)) {
            QPixmapCache::insert(path, pix);
            return pix;
        } else {
            qWarning() << "PortraitManager: Failed to load image from path:" << path;
        }
    } else {
        return {};
    }

    return {};
}

QPixmap PortraitManager::getPortrait(const QString &key, const bool bearForm)
{
    if (m_fallbackPixmap.isNull()) {
        m_fallbackPixmap.load(":/pixmaps/char-room-sel.png");
    }

    if (key == kForceFallback) {
        return m_fallbackPixmap;
    }

    if (bearForm) {
        const QString bearOverride = bearOverrideFor(key);
        if (!bearOverride.isEmpty() && bearOverride != kForceFallback) {
            if (QPixmap selected = loadPortrait(bearOverride); !selected.isNull()) {
                return selected;
            }
        }

        const QString defaultBearName = getConfig().groupManager.defaultBearPortrait;
        if (!defaultBearName.isEmpty()) {
            if (QPixmap defaultBear = loadPortrait(defaultBearName); !defaultBear.isNull()) {
                return defaultBear;
            }
        }
        if (QPixmap builtInBear = loadPortrait(QStringLiteral("Bear-M")); !builtInBear.isNull()) {
            return builtInBear;
        }

        // Keep self visible even if neither the selected image nor Bear-M.png is available.
        return getPortrait(key, false);
    }

    const QString portraitOverride = overrideFor(key);
    if (portraitOverride == kForceFallback) {
        return m_fallbackPixmap;
    }

    const QString lookup = portraitOverride.isEmpty() ? key : portraitOverride;
    if (QPixmap portrait = loadPortrait(lookup); !portrait.isNull()) {
        return portrait;
    }

    qWarning() << "PortraitManager: No match found for key:" << normalizeKey(lookup);
    return m_fallbackPixmap;
}

PortraitManager &portraitManager()
{
    static PortraitManager instance; // created on first call (post-QGuiApp)
    return instance;
}

MMTextureId PortraitManager::textureIdFor(const QString &key, const bool bearForm)
{
    const QString cacheKey = textureCacheKey(key, bearForm);
    if (m_textureCache.contains(cacheKey))
        return m_textureCache.value(cacheKey);

    return INVALID_MM_TEXTURE_ID;
}

MMTextureId PortraitManager::uploadNow(const QString &key, const bool bearForm, const QPixmap &px)
{
    SharedMMTexture tex = makeTextureFromPixmap(px);
    MMTextureId id = tex->getId();

    if (id == INVALID_MM_TEXTURE_ID)
        return id;

    m_ownedTextures.push_back(std::move(tex));
    m_textureCache.insert(textureCacheKey(key, bearForm), id);
    return id;
}

void PortraitManager::clearOpenGLTextures(OpenGL &gl)
{
    for (const SharedMMTexture &texture : m_ownedTextures) {
        gl.setTextureLookup(texture->getId(), {});
    }
    m_textureCache.clear();
    m_ownedTextures.clear();
    m_pendingTextureChanges = false;
}

void PortraitManager::processPendingTextureChanges(OpenGL &gl)
{
    if (m_pendingTextureChanges && QOpenGLContext::currentContext()) {
        clearOpenGLTextures(gl);
    }
}

void PortraitManager::invalidateTextures()
{
    m_pendingTextureChanges = true;
}

void PortraitManager::cleanupOpenGLTexturesIfCreated(OpenGL &gl)
{
    if (g_portraitManager != nullptr && QOpenGLContext::currentContext() != nullptr) {
        g_portraitManager->clearOpenGLTextures(gl);
    }
}

// retrieve pointer later
SharedMMTexture PortraitManager::textureById(MMTextureId id) const
{
    for (const auto &ptr : m_ownedTextures)
        if (ptr->getId() == id)
            return ptr;
    return {};
}
