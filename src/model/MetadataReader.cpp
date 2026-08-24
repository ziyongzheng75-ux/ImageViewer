#include "MetadataReader.h"

#include <exiv2/exiv2.hpp>

#include <QFileInfo>
#include <QMutex>

#include <cmath>
#include <limits>

// ============================================================================
// 匿名命名空间：辅助函数
// ============================================================================
namespace {

/** exiv2（内置 Adobe XMP SDK）非线程安全：
 *  多线程并发首次访问会触发 XMP_EnterCriticalRegion 竞态（error 11）
 *  甚至段错误。后台 EXIF 预取与主线程同步读取可能同时进行，必须全局串行。 */
static QMutex g_exiv2Mutex;

/** 尝试从 exifData 中读取一个标签的字符串值，失败返回空字符串 */
QString readExifTag(const Exiv2::ExifData &exifData, const char *key)
{
    try {
        Exiv2::ExifKey exifKey(key);
        auto it = exifData.findKey(exifKey);
        if (it != exifData.end()) {
            return QString::fromStdString(it->toString());
        }
    } catch (const Exiv2::Error &) {
        // tag 不存在或解析失败，返回空
    }
    return {};
}

/** 获取标签的浮点值，失败返回 NaN */
double readExifFloat(const Exiv2::ExifData &exifData, const char *key)
{
    try {
        Exiv2::ExifKey exifKey(key);
        auto it = exifData.findKey(exifKey);
        if (it != exifData.end()) {
            return it->toFloat();
        }
    } catch (const Exiv2::Error &) {
    }
    return std::numeric_limits<double>::quiet_NaN();
}

/** 获取标签的整数（2 字节/4 字节）值，失败返回 -1 */
long readExifLong(const Exiv2::ExifData &exifData, const char *key)
{
    try {
        Exiv2::ExifKey exifKey(key);
        auto it = exifData.findKey(exifKey);
        if (it != exifData.end()) {
            return static_cast<long>(it->toInt64());
        }
    } catch (const Exiv2::Error &) {
    }
    return -1;
}

// ---------------------------------------------------------------------------
// 各字段的格式化函数
// ---------------------------------------------------------------------------

QString formatAperture(const Exiv2::ExifData &exifData)
{
    double f = readExifFloat(exifData, "Exif.Photo.FNumber");
    if (std::isnan(f) || f <= 0.0) {
        // 备选：Exif.Photo.ApertureValue (APEX 值，需换算)
        double av = readExifFloat(exifData, "Exif.Photo.ApertureValue");
        if (!std::isnan(av) && av > 0.0) {
            f = std::exp(av * std::log(2.0) / 2.0);
        }
    }
    if (std::isnan(f) || f <= 0.0)
        return {};

    // 保留一位小数，去除尾随零
    return QString("f/%1").arg(f, 0, 'f', 1);
}

QString formatShutterSpeed(const Exiv2::ExifData &exifData)
{
    double t = readExifFloat(exifData, "Exif.Photo.ExposureTime");
    if (std::isnan(t) || t <= 0.0)
        return {};

    // 尝试找精确有理数：ExposureTime 在 exiv2 中以 Rational 存储
    QString raw = readExifTag(exifData, "Exif.Photo.ExposureTime");
    if (!raw.isEmpty()) {
        // exiv2 的 toString 对于 Rational 返回 "numerator/denominator"
        auto slashPos = raw.indexOf('/');
        if (slashPos != -1) {
            bool numOk = false, denOk = false;
            long num = raw.left(slashPos).toLong(&numOk);
            long den = raw.mid(slashPos + 1).toLong(&denOk);
            if (numOk && denOk && den > 0) {
                if (den == 1) {
                    // 整秒：30" → "30\""
                    return QString("%1\"").arg(num);
                }
                // 分数：1/200
                return QString("1/%1").arg(den / num); // 简化
            }
        }
    }

    // 回退：浮点格式化
    if (t >= 1.0) {
        return QString("%1\"").arg(static_cast<int>(std::round(t)));
    } else {
        int den = static_cast<int>(std::round(1.0 / t));
        return QString("1/%1").arg(den);
    }
}

QString formatIso(const Exiv2::ExifData &exifData)
{
    long iso = readExifLong(exifData, "Exif.Photo.ISOSpeedRatings");
    if (iso > 0)
        return QString::number(iso);
    return {};
}

QString formatFocalLength(const Exiv2::ExifData &exifData)
{
    double fl = readExifFloat(exifData, "Exif.Photo.FocalLength");
    if (std::isnan(fl) || fl <= 0.0)
        return {};
    // "50mm" 或 "24mm"
    return QString("%1mm").arg(static_cast<int>(std::round(fl)));
}

QString formatCameraModel(const Exiv2::ExifData &exifData)
{
    // 只返回机身型号（如 "NIKON Z6"），不加公司名（如 "NIKON CORPORATION"）
    // 因为看到型号就知道是哪家的了
    QString model = readExifTag(exifData, "Exif.Image.Model").trimmed();
    if (!model.isEmpty())
        return model;

    // 没有 Model 标签时回退到 Make
    return readExifTag(exifData, "Exif.Image.Make").trimmed();
}

QString formatLensModel(const Exiv2::ExifData &exifData)
{
    // 首选标准 LensModel 标签（大部分相机都写入）
    QString lens = readExifTag(exifData, "Exif.Photo.LensModel").trimmed();
    if (!lens.isEmpty())
        return lens;

    // 回退 1：Exif.NikonLd3.Lens（尼康老机身）
    lens = readExifTag(exifData, "Exif.NikonLd3.Lens").trimmed();
    if (!lens.isEmpty())
        return lens;

    // 回退 2：Exif.NikonLd2.Lens
    lens = readExifTag(exifData, "Exif.NikonLd2.Lens").trimmed();
    if (!lens.isEmpty())
        return lens;

    // 回退 3：Exif.NikonLd1.Lens
    lens = readExifTag(exifData, "Exif.NikonLd1.Lens").trimmed();
    if (!lens.isEmpty())
        return lens;

    // 回退 4：Exif.CanonCs.LensType（佳能）
    // 这个返回的是数字，需要查表，暂时跳过

    return {};
}

QString formatDateTimeOriginal(const Exiv2::ExifData &exifData)
{
    QString dt = readExifTag(exifData, "Exif.Photo.DateTimeOriginal");
    if (dt.isEmpty()) {
        // 备选：Exif.Photo.DateTimeDigitized 或 Exif.Image.DateTime
        dt = readExifTag(exifData, "Exif.Photo.DateTimeDigitized");
    }
    if (dt.isEmpty()) {
        dt = readExifTag(exifData, "Exif.Image.DateTime");
    }
    if (dt.isEmpty())
        return {};

    // exiv2 格式： "2026:07:18 14:30:00"
    // 目标格式： "2026-07-18 14:30:00"
    if (dt.length() >= 10 && dt[4] == ':' && dt[7] == ':') {
        dt[4] = '-';
        dt[7] = '-';
    }
    return dt;
}

QString formatExposureBias(const Exiv2::ExifData &exifData)
{
    double eb = readExifFloat(exifData, "Exif.Photo.ExposureBiasValue");
    if (std::isnan(eb))
        return {};

    // 保留 2 位小数，总是显示正负号
    return QString("%1%2")
        .arg(eb >= 0 ? '+' : '-')
        .arg(std::abs(eb), 0, 'f', 2);
}

/** 尝试从 exifData 中读取所有字段组装为 PhotoMetadata */
PhotoMetadata readAllMetadata(const Exiv2::ExifData &exifData)
{
    PhotoMetadata meta;
    meta.aperture        = formatAperture(exifData);
    meta.shutterSpeed    = formatShutterSpeed(exifData);
    meta.iso             = formatIso(exifData);
    meta.focalLength     = formatFocalLength(exifData);
    meta.cameraModel     = formatCameraModel(exifData);
    meta.lensModel       = formatLensModel(exifData);
    meta.dateTimeOriginal = formatDateTimeOriginal(exifData);
    meta.exposureBias    = formatExposureBias(exifData);
    return meta;
}

} // anonymous namespace

// ============================================================================
// PhotoMetadata
// ============================================================================

bool PhotoMetadata::isEmpty() const
{
    return aperture.isEmpty()
        && shutterSpeed.isEmpty()
        && iso.isEmpty()
        && focalLength.isEmpty()
        && cameraModel.isEmpty()
        && lensModel.isEmpty()
        && dateTimeOriginal.isEmpty()
        && exposureBias.isEmpty();
}

// ============================================================================
// MetadataReader
// ============================================================================

MetadataReader::MetadataReader(QObject *parent)
    : QObject(parent)
{
}

PhotoMetadata MetadataReader::readMetadata(const QString &filePath) const
{
    // 串行化所有 exiv2 访问（见 g_exiv2Mutex 注释）
    QMutexLocker locker(&g_exiv2Mutex);

    // 检查文件是否存在
    QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile())
        return {};

    try {
        auto image = Exiv2::ImageFactory::open(filePath.toStdString());
        image->readMetadata();

        Exiv2::ExifData &exifData = image->exifData();
        if (exifData.empty())
            return {};

        return readAllMetadata(exifData);
    } catch (const Exiv2::Error &e) {
        Q_UNUSED(e)
        return {};
    }
}

QMap<QString, PhotoMetadata> MetadataReader::readBatch(const QStringList &filePaths) const
{
    QMap<QString, PhotoMetadata> results;

    for (const QString &path : filePaths) {
        results.insert(path, readMetadata(path));
    }

    return results;
}
