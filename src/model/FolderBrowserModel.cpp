#include "FolderBrowserModel.h"
#include "ImageFormats.h"
#include <QDir>
#include <QFileInfo>
#include <QCollator>
#include <algorithm>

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

    QFileInfoList dirs = dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable);
    QFileInfoList files = dir.entryInfoList(QDir::Files | QDir::Readable);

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
