#ifndef EXIFFILESYSTEMMODEL_H
#define EXIFFILESYSTEMMODEL_H

#include <QFileSystemModel>
#include <QHash>
#include "MetadataReader.h"

/**
 * @brief 在 QFileSystemModel 基础上扩展 快门/光圈/ISO 三列（照片 EXIF）
 *
 * 前 4 列（Name/Size/Type/Modified）行为与 QFileSystemModel 完全一致；
 * 新增第 4~6 列显示拍摄参数：快门、光圈、ISO。
 * 元数据按需读取 + 缓存（同一文件只读一次），无数据的文件/文件夹显示空。
 */
class ExifFileSystemModel : public QFileSystemModel
{
    Q_OBJECT

public:
    explicit ExifFileSystemModel(QObject *parent = nullptr);

    enum {
        BaseColumnCount = 4,   // Name / Size / Type / Modified
        ExifShutter = 4,       // 快门
        ExifAperture = 5,      // 光圈
        ExifIso = 6,           // ISO
        ColumnCount = 7
    };

    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

private:
    /** 读取并缓存路径的元数据（重复请求不读盘；无 EXIF 返回空结构） */
    const PhotoMetadata &metadataFor(const QString &path) const;

    MetadataReader m_reader;
    mutable QHash<QString, PhotoMetadata> m_metaCache;
};

#endif // EXIFFILESYSTEMMODEL_H
