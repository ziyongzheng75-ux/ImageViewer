#include "ExifFileSystemModel.h"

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
        }
        return {};
    }
    return QFileSystemModel::data(index, role);
}

QVariant ExifFileSystemModel::headerData(int section, Qt::Orientation orientation,
                                         int role) const
{
    if (orientation == Qt::Horizontal && section >= ExifShutter
            && role == Qt::DisplayRole) {
        switch (section) {
        case ExifShutter:  return QStringLiteral("快门");
        case ExifAperture: return QStringLiteral("光圈");
        case ExifIso:      return QStringLiteral("ISO");
        }
        return {};
    }
    return QFileSystemModel::headerData(section, orientation, role);
}
