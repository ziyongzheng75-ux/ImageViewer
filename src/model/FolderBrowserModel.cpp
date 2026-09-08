#include "FolderBrowserModel.h"
#include "ImageFormats.h"
#include <QDir>
#include <QFileInfo>
#include <QCollator>
#include <algorithm>

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

/**
 * @brief 原生枚举磁盘根目录 "/" 的子项（Qt 6.4.2 在 macOS 26 上枚举根目录
 *        只返回 4 个 firmlink 目录，Volumes 等其余条目全部缺失 —— Qt 缺陷，
 *        raw readdir 实测可拿到全部条目）。其他目录不受影响，仍走 Qt 路径。
 */
void listRootNative(const QString &root, QFileInfoList *dirs, QFileInfoList *files)
{
    DIR *d = ::opendir(root.toLocal8Bit().constData());
    if (!d)
        return;

    struct dirent *e;
    while ((e = ::readdir(d)) != nullptr) {
        const QString name = QString::fromLocal8Bit(e->d_name);
        // 与 Qt 枚举一致：跳过 . / .. 与隐藏条目（.vol、.resolve 等）
        if (name.isEmpty() || name.startsWith(QLatin1Char('.')))
            continue;

        const QString path = root + QLatin1Char('/') + name;
        struct stat st;
        if (::stat(path.toLocal8Bit().constData(), &st) != 0)
            continue;

        if (S_ISDIR(st.st_mode)) {
            // 与 QDir::Readable 过滤一致：跳过不可读目录
            if (::access(path.toLocal8Bit().constData(), R_OK) == 0)
                dirs->append(QFileInfo(path));
        } else if (S_ISREG(st.st_mode)) {
            if (supportedImageExtensions().contains(
                    QLatin1Char('.') + QFileInfo(path).suffix().toLower()))
                files->append(QFileInfo(path));
        }
    }
    ::closedir(d);
}

} // namespace

FolderBrowserModel::FolderBrowserModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int FolderBrowserModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return m_entries.size();
}

QVariant FolderBrowserModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return {};

    const Entry &entry = m_entries.at(index.row());

    switch (role) {
    case FilePathRole:
        return entry.path;
    case FileNameRole:
    case Qt::DisplayRole:
        return QFileInfo(entry.path).fileName();
    case IsFolderRole:
        return entry.isFolder;
    default:
        return {};
    }
}

void FolderBrowserModel::setFolder(const QString &path)
{
    beginResetModel();
    m_folderPath = path;
    m_entries.clear();
    scanFolder();
    endResetModel();

    emit folderChanged(m_folderPath);
}

void FolderBrowserModel::refresh()
{
    beginResetModel();
    m_entries.clear();
    scanFolder();
    endResetModel();

    emit folderChanged(m_folderPath);
}

QString FolderBrowserModel::filePathAt(int index) const
{
    if (index < 0 || index >= m_entries.size())
        return {};
    return m_entries.at(index).path;
}

bool FolderBrowserModel::isFolderAt(int index) const
{
    if (index < 0 || index >= m_entries.size())
        return false;
    return m_entries.at(index).isFolder;
}

void FolderBrowserModel::scanFolder()
{
    QDir dir(m_folderPath);
    if (!dir.exists())
        return;

    // 自然排序（数字感知）：img2 < img10
    QCollator collator;
    collator.setNumericMode(true);

    QFileInfoList dirs;
    QFileInfoList files;
    if (m_folderPath == QLatin1String("/")) {
        // 根目录：Qt 枚举缺陷 → 原生 readdir 补全（见 listRootNative 注释）
        listRootNative(m_folderPath, &dirs, &files);
    } else {
        dirs  = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable);
        files = dir.entryInfoList(QDir::Files | QDir::Readable);
    }

    auto byName = [&collator](const QFileInfo &a, const QFileInfo &b) {
        return collator.compare(a.fileName(), b.fileName()) < 0;
    };
    std::sort(dirs.begin(), dirs.end(), byName);
    std::sort(files.begin(), files.end(), byName);

    // 文件夹在前，图片在后
    for (const QFileInfo &d : dirs)
        m_entries.append({d.absoluteFilePath(), true});

    for (const QFileInfo &f : files) {
        if (supportedImageExtensions().contains("." + f.suffix().toLower()))
            m_entries.append({f.absoluteFilePath(), false});
    }
}
