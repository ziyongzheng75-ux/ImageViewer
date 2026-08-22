#include "ImageFileModel.h"
#include "ImageFormats.h"
#include <QDir>
#include <QFileInfo>

ImageFileModel::ImageFileModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ImageFileModel::rowCount(const QModelIndex &parent) const
{
    // QAbstractListModel 是一维列表，没有子项
    if (parent.isValid())
        return 0;
    return m_filePaths.size();
}

QVariant ImageFileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_filePaths.size())
        return {};

    const QString &path = m_filePaths.at(index.row());

    switch (role) {
    case FilePathRole:
        return path;
    case FileNameRole:
        return QFileInfo(path).fileName();
    case Qt::DisplayRole:
        return QFileInfo(path).fileName();
    default:
        return {};
    }
}

void ImageFileModel::setFolder(const QString &path)
{
    // 如果和当前文件夹一样，不做任何事
    if (m_folderPath == path)
        return;

    beginResetModel();       // 通知视图：数据要全换了
    m_folderPath = path;
    m_filePaths.clear();
    scanFolder();
    endResetModel();         // 通知视图：数据换完了，请刷新

    emit folderChanged(m_folderPath);
    emit imageCountChanged(m_filePaths.size());
}

QString ImageFileModel::filePathAt(int index) const
{
    if (index < 0 || index >= m_filePaths.size())
        return {};
    return m_filePaths.at(index);
}

int ImageFileModel::indexOf(const QString &filePath) const
{
    return m_filePaths.indexOf(filePath);
}

void ImageFileModel::scanFolder()
{
    QDir dir(m_folderPath);
    if (!dir.exists())
        return;

    // 获取所有文件，按文件名排序
    QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Readable,
                                              QDir::Name);

    for (const QFileInfo &info : entries) {
        if (isImageFile(info.suffix().toLower())) {
            m_filePaths.append(info.absoluteFilePath());
        }
    }
}

bool ImageFileModel::isImageFile(const QString &ext) const
{
    return supportedImageExtensions().contains("." + ext);
}

void ImageFileModel::refresh()
{
    beginResetModel();
    m_filePaths.clear();
    scanFolder();
    endResetModel();

    emit folderChanged(m_folderPath);
    emit imageCountChanged(m_filePaths.size());
}
