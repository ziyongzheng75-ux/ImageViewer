#include "ExifFileSystemModel.h"
#include "ImageProvider.h"

#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>

// 列表缩略图源图固定最大尺寸：最大级别 72px × dpr(2) = 144px
static const int kThumbSrcMax = 144;

ExifFileSystemModel::ExifFileSystemModel(QObject *parent)
    : QFileSystemModel(parent)
{
}

int ExifFileSystemModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return ColumnCount;
}

const PhotoMetadata &ExifFileSystemModel::metadataFor(const QString &path) const
{
    auto it = m_metaCache.find(path);
    if (it != m_metaCache.end())
        return it.value();
    // 读取失败会返回全空结构，同样入缓存，避免对无 EXIF 的文件反复读盘
    return *m_metaCache.insert(path, m_reader.readMetadata(path));
}

QVariant ExifFileSystemModel::data(const QModelIndex &index, int role) const
{
    // 第 0 列装饰：真实缩略图（文件夹走基类文件夹图标；取不到缩略图也走基类）
    if (index.column() == 0 && role == Qt::DecorationRole) {
        const QPixmap pm = thumbnailFor(filePath(index));
        if (!pm.isNull())
            return pm;
    }

    // Size 列改为左对齐（QFileSystemModel 默认对数字列右对齐）
    if (index.column() == 1 && role == Qt::TextAlignmentRole)
        return QVariant(Qt::AlignLeft | Qt::AlignVCenter);

    if (index.column() >= ExifShutter && role == Qt::DisplayRole) {
        // 过滤器已保证当前行的文件是图片；文件夹读 EXIF 失败返回空
        const PhotoMetadata &m = metadataFor(filePath(index));
        switch (index.column()) {
        case ExifShutter:  return m.shutterSpeed;
        case ExifAperture: return m.aperture;
        case ExifIso:      return m.iso;
        case ExifCamera:   return m.cameraModel;
        case ExifLens:     return m.lensModel;
        case ExifFocalLength:    return m.focalLength;
        case ExifDateTimeOriginal: return m.dateTimeOriginal;
        case ExifExposureBias:   return m.exposureBias;
        }
        return {};
    }
    return QFileSystemModel::data(index, role);
}

QVariant ExifFileSystemModel::headerData(int section, Qt::Orientation orientation,
                                         int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole) {
        // 第一列固定英文 "Name"（QFileSystemModel 会随系统语言显示"文件名"）
        if (section == 0)
            return QStringLiteral("Name");
        if (section < ExifShutter)
            return QFileSystemModel::headerData(section, orientation, role);
        switch (section) {
        case ExifShutter:  return QStringLiteral("快门");
        case ExifAperture: return QStringLiteral("光圈");
        case ExifIso:      return QStringLiteral("ISO");
        case ExifCamera:   return QStringLiteral("相机");
        case ExifLens:     return QStringLiteral("镜头");
        case ExifFocalLength:    return QStringLiteral("焦距");
        case ExifDateTimeOriginal: return QStringLiteral("拍摄时间");
        case ExifExposureBias:   return QStringLiteral("曝光补偿");
        }
        return {};
    }
    return QFileSystemModel::headerData(section, orientation, role);
}

// ── 缩略图 ────────────────────────────────────────────────────────────────

void ExifFileSystemModel::setImageProvider(ImageProvider *provider)
{
    if (m_provider)
        disconnect(m_provider, nullptr, this, nullptr);
    m_provider = provider;
    if (m_provider) {
        connect(m_provider, &ImageProvider::rawThumbnailReady,
                this, &ExifFileSystemModel::onRawThumbnailReady);
    }
}

void ExifFileSystemModel::setThumbSize(int px)
{
    if (m_thumbPx == px)
        return;
    m_thumbPx = px;
    // 源图（144px）常驻不重读文件；只清绘制缓存，级别切换纯内存缩放
    m_thumbDrawCache.clear();
}

void ExifFileSystemModel::clearThumbnailCaches()
{
    m_thumbSrcCache.clear();
    m_thumbDrawCache.clear();
    m_thumbMiss.clear();
}

void ExifFileSystemModel::invalidatePath(const QString &path)
{
    m_thumbSrcCache.remove(path);
    m_thumbDrawCache.remove(path);
    m_thumbMiss.remove(path);
    m_metaCache.remove(path);
}

QPixmap ExifFileSystemModel::thumbnailFor(const QString &path) const
{
    // 文件夹：返回空，由基类提供文件夹图标
    if (QFileInfo(path).isDir())
        return {};

    // L1（16px）：图标太小看不出内容，不加载缩略图（也不排队 RAW 解码），
    // 返回空走基类的通用文件图标；切到 L2/L3 时 setThumbSize 清绘制缓存后正常加载
    if (m_thumbPx <= 16)
        return {};

    const int dpr = qMax(1, qRound(qApp->devicePixelRatio()));
    const QSize px(m_thumbPx * dpr, m_thumbPx * dpr);

    // 同尺寸已缓存 → 直接返回
    auto it = m_thumbDrawCache.constFind(path);
    if (it != m_thumbDrawCache.end() && it->size() == px)
        return *it;

    QImage src = m_thumbSrcCache.value(path);
    if (src.isNull() && !m_thumbMiss.contains(path) && !m_thumbPending.contains(path)) {
        // 未解码：排队后台解码，本次返回空（通用文件图标），完成后 dataChanged 重绘。
        // 严禁主线程同步解码 —— QTreeView::updateGeometries 为算滚动条高度会对
        // 每一行取 DecorationRole，全文件夹同步解码内嵌预览会把 UI 冻住数秒
        // （实测 108 张 NEF：主线程 100% 占用超过 1.5s）
        m_thumbPending.insert(path);
        ImageProvider *provider = m_provider;
        QPointer<ExifFileSystemModel> guard(const_cast<ExifFileSystemModel *>(this));
        (void)QtConcurrent::run([guard, provider, path]() {
            if (!guard || !provider)
                return;
            QImage img = provider->quickThumbnail(path, kThumbSrcMax);
            QMetaObject::invokeMethod(guard, [guard, provider, path, img]() {
                if (!guard)
                    return;
                guard->m_thumbPending.remove(path);
                if (img.isNull()) {
                    // 无内嵌预览的 RAW：灰色占位 + 排队后台 RAW 解码（同旧行为）
                    guard->m_thumbMiss.insert(path);
                    provider->requestRawThumbnail(path, kThumbSrcMax, 0);
                } else {
                    guard->m_thumbSrcCache.insert(path, img);
                }
                const QModelIndex idx = guard->index(path);
                if (idx.isValid())
                    emit guard->dataChanged(idx, idx, { Qt::DecorationRole });
            }, Qt::QueuedConnection);
        });
        return {};
    }

    if (src.isNull()) {
        // 解码失败（无内嵌预览的 RAW）：灰色占位（与网格占位同色）
        if (m_thumbMiss.contains(path)) {
            QPixmap ph(px);
            ph.fill(QColor(58, 58, 58));
            ph.setDevicePixelRatio(dpr);
            return ph;
        }
        return {};
    }

    QPixmap out = QPixmap::fromImage(src).scaled(px, Qt::KeepAspectRatio,
                                                 Qt::SmoothTransformation);
    out.setDevicePixelRatio(dpr);
    m_thumbDrawCache.insert(path, out);
    return out;
}

void ExifFileSystemModel::onRawThumbnailReady(const QString &filePath, const QImage &thumb)
{
    if (thumb.isNull())
        return;

    m_thumbSrcCache.insert(filePath, thumb);
    m_thumbMiss.remove(filePath);
    m_thumbDrawCache.remove(filePath);

    // 通知视图重绘该行（列 0 的图标）
    const QModelIndex idx = index(filePath);
    if (idx.isValid())
        emit dataChanged(idx, idx, { Qt::DecorationRole });
}
