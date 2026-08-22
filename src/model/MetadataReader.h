#ifndef METADATAREADER_H
#define METADATAREADER_H

#include <QObject>
#include <QString>
#include <QMap>
#include <QStringList>

/**
 * @brief 照片的 EXIF 元数据
 *
 * 所有字段以 QString 返回，缺失的字段为空字符串。
 * 调用 isEmpty() 可快速判断是否成功读取到有效数据。
 */
struct PhotoMetadata {
    QString aperture;        ///< 光圈值，如 "f/2.8"
    QString shutterSpeed;    ///< 快门速度，如 "1/200" 或 "30\""
    QString iso;             ///< ISO，如 "400"
    QString focalLength;     ///< 焦距，如 "50mm"
    QString cameraModel;     ///< 机身型号，如 "NIKON D850"
    QString lensModel;       ///< 镜头型号，如 "24-70mm f/2.8"
    QString dateTimeOriginal; ///< 拍摄时间，如 "2026-07-18 14:30:00"
    QString exposureBias;    ///< 曝光补偿，如 "+0.33"

    /** 所有字段都为空时返回 true */
    bool isEmpty() const;
};

/**
 * @brief 用 exiv2 读取照片 EXIF 元数据
 *
 * 支持 NEF / JPG / TIFF / PNG 等常见格式（由 exiv2 底层支持）。
 * 提供单文件读取和批量读取两个接口。
 */
class MetadataReader : public QObject
{
    Q_OBJECT

public:
    explicit MetadataReader(QObject *parent = nullptr);

    /**
     * @brief 读取单张照片的元数据
     * @param filePath  图片文件的绝对路径
     * @return PhotoMetadata，读取失败时所有字段为空
     */
    PhotoMetadata readMetadata(const QString &filePath) const;

    /**
     * @brief 批量读取元数据（用于序列图下方快速显示）
     * @param filePaths 图片文件路径列表
     * @return 文件路径 → PhotoMetadata 的映射
     */
    QMap<QString, PhotoMetadata> readBatch(const QStringList &filePaths) const;
};

#endif // METADATAREADER_H
