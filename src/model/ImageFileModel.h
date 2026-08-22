#ifndef IMAGEFILEMODEL_H
#define IMAGEFILEMODEL_H

#include <QAbstractListModel>
#include <QStringList>

class ImageFileModel : public QAbstractListModel
{
    Q_OBJECT

public:
    // 自定义角色：视图可以通过这些角色获取数据
    enum Roles {
        FilePathRole = Qt::UserRole + 1,  // 完整路径
        FileNameRole,                      // 仅文件名
    };

    explicit ImageFileModel(QObject *parent = nullptr);

    // === QAbstractListModel 接口（视图会调用这些） ===
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // === 自定义接口 ===
    void setFolder(const QString &path);

    /** @brief 重新扫描当前目录（外部文件变化后刷新，如复制完成） */
    void refresh();

    QString folderPath() const { return m_folderPath; }
    QString filePathAt(int index) const;
    int indexOf(const QString &filePath) const;
    int count() const { return m_filePaths.size(); }

signals:
    void folderChanged(const QString &path);
    void imageCountChanged(int count);

private:
    void scanFolder();
    bool isImageFile(const QString &ext) const;

    QString m_folderPath;
    QStringList m_filePaths;
};

#endif // IMAGEFILEMODEL_H
