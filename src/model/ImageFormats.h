#ifndef IMAGEFORMATS_H
#define IMAGEFORMATS_H

#include <QStringList>

/**
 * @brief 所有支持的图片扩展名（含点、小写）
 *
 * 供 ImageFileModel / FolderBrowserModel / DirectoryPanel 等处复用，
 * 避免多处维护重复列表。
 */
inline QStringList supportedImageExtensions()
{
    static const QStringList list = {
        // 通用格式
        ".jpg", ".jpeg", ".png", ".bmp", ".tiff", ".tif", ".webp",
        // Adobe
        ".psd", ".psb",
        // Nikon
        ".nef", ".nrw",
        // Canon
        ".cr2", ".cr3", ".crw",
        // Sony
        ".arw", ".srf", ".sr2",
        // Fuji
        ".raf",
        // Panasonic
        ".rw2",
        // Olympus
        ".orf",
        // Pentax
        ".pef",
        // Sigma
        ".x3f",
        // Adobe DNG
        ".dng",
        // 其他
        ".ico", ".gif", ".svg",
    };
    return list;
}

#endif // IMAGEFORMATS_H
