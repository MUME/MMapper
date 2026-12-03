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

void PortraitManager::setOverride(const bool bearForm,
                                  const QString &displayName,
                                  const QString &portraitName)
{
    // persisted immediately, like HotkeyManager, since config is otherwise only saved on exit
    GroupConfig &group = bearForm ? setConfig().bearPortraits : setConfig().portraits;
    QVariantMap data = group.data();
    data[portraitOverrideKey(displayName)] = portraitName;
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
    // any change to the saved choices (from anywhere) refreshes every view
    setConfig().portraits.registerChangeCallback(m_configLifetime, [this]() { onChoicesChanged(); });
    setConfig().bearPortraits.registerChangeCallback(m_configLifetime,
                                                     [this]() { onChoicesChanged(); });
    scanDirectories();

    m_rescanTimer.setSingleShot(true);
#ifndef Q_OS_WASM
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() {
        scheduleDirectoryScan();
    });
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, [this]() {
        scheduleDirectoryScan();
    });
#endif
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

    const auto existingPortrait = m_availableFiles.constFind(normalizePortraitName(portraitName));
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
    m_scaledCache.clear();
    m_warnedMissing.clear();
    m_availableFiles.clear();
#ifndef Q_OS_WASM
    const QStringList watchedFiles = m_watcher.files();
    const QStringList watchedDirectories = m_watcher.directories();
    if (!watchedFiles.isEmpty()) {
        m_watcher.removePaths(watchedFiles);
    }
    if (!watchedDirectories.isEmpty()) {
        m_watcher.removePaths(watchedDirectories);
    }
#endif

    const QString userPortraitsDir = QDir(getConfig().canvas.resourcesDirectory)
                                         .filePath(QStringLiteral("portraits"));
    const QString assetPortraitsDir = QDir(getAssetsPath()).filePath(QStringLiteral("portraits"));

    const QList<QByteArray> supportedFormats = QImageReader::supportedImageFormats();
    const QSet<QByteArray> formats(supportedFormats.begin(), supportedFormats.end());

    // Scan from highest to lowest priority. The user's resource directory overrides
    // sideloaded assets, which override built-in Qt resources.
    const auto scanDirectory = [this, &formats](const QString &path, MAYBE_UNUSED const bool watch) {
        if (path.isEmpty()) {
            return;
        }

        const QDir dir(path);
        if (!dir.exists()) {
            return;
        }

#ifndef Q_OS_WASM
        if (watch) {
            m_watcher.addPath(path);
            QDirIterator directories(path,
                                     QDir::Dirs | QDir::NoDotAndDotDot,
                                     QDirIterator::Subdirectories);
            while (directories.hasNext()) {
                m_watcher.addPath(directories.next());
            }
        }
#endif

        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString filePath = it.next();
            const QFileInfo info(filePath);
            if (!formats.contains(info.suffix().toLower().toUtf8())) {
                continue;
            }

            const QString key = normalizePortraitName(info.completeBaseName());
            if (!key.isEmpty() && !m_availableFiles.contains(key)) {
                m_availableFiles.insert(key, filePath);
#ifndef Q_OS_WASM
                if (watch) {
                    m_watcher.addPath(filePath);
                }
#endif
            }
        }
    };

    // Preserve the existing mod-first lookup, then fall back to packaged assets
    // and finally to any portrait images compiled into the Qt resource system.
    scanDirectory(userPortraitsDir, true);
    scanDirectory(assetPortraitsDir, false);
    scanDirectory(QStringLiteral(":/portraits"), false);

#ifndef Q_OS_WASM
    if (!QDir(userPortraitsDir).exists()) {
        m_watcher.addPath(QFileInfo(userPortraitsDir).absolutePath());
    }
#endif

    m_pendingTextureChanges = true;
    emit sig_portraitsChanged();
}

QPixmap PortraitManager::loadFile(const QString &path)
{
    QPixmap pix;
    if (QPixmapCache::find(path, &pix)) {
        return pix;
    }
    if (pix.load(path)) {
        QPixmapCache::insert(path, pix);
        return pix;
    }
    qWarning() << "PortraitManager: failed to load image from path:" << path;
    return {};
}

QPixmap PortraitManager::getPortrait(const QString &displayName, const bool bearForm)
{
    if (m_fallbackPixmap.isNull()) {
        m_fallbackPixmap.load(":/pixmaps/char-room-sel.png");
    }

    const auto &config = getConfig();
    const PortraitLookupData data{config.portraits.data(),
                                  config.bearPortraits.data(),
                                  config.groupManager.defaultBearPortrait,
                                  m_availableFiles};
    const PortraitChoice choice = resolvePortrait(data, displayName, bearForm);

    if (!choice.path.isEmpty()) {
        if (QPixmap pix = loadFile(choice.path); !pix.isNull()) {
            return pix;
        }
    } else if (choice.missing) {
        // only once per name until the next rescan, since this is called while painting
        if (!m_warnedMissing.contains(displayName)) {
            m_warnedMissing.insert(displayName);
            qInfo() << "PortraitManager: no portrait found for" << displayName;
        }
    }
    return m_fallbackPixmap;
}

QPixmap PortraitManager::getScaledPortrait(const QString &displayName,
                                           const bool bearForm,
                                           const int size,
                                           const qreal devicePixelRatio)
{
    const QString cacheKey = QStringLiteral("%1:%2:%3:%4")
                                 .arg(bearForm ? 1 : 0)
                                 .arg(size)
                                 .arg(qRound(devicePixelRatio * 100.0))
                                 .arg(portraitOverrideKey(displayName));
    if (const auto it = m_scaledCache.constFind(cacheKey); it != m_scaledCache.constEnd()) {
        return it.value();
    }
    QPixmap scaled = getPortrait(displayName, bearForm);
    if (!scaled.isNull() && size > 0) {
        // scale to physical pixels so HiDPI screens stay sharp
        const int physical = qRound(size * devicePixelRatio);
        scaled = scaled.scaled(physical, physical, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(devicePixelRatio);
    }
    m_scaledCache.insert(cacheKey, scaled);
    return scaled;
}

void PortraitManager::onChoicesChanged()
{
    m_scaledCache.clear();
    m_pendingTextureChanges = true;
    emit sig_portraitsChanged();
}

void PortraitManager::setDefaultBearPortrait(const QString &portraitName)
{
    setConfig().groupManager.defaultBearPortrait = portraitName;
    getConfig().write();
    onChoicesChanged();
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
