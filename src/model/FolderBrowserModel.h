#ifndef FOLDERBROWSERMODEL_H
#define FOLDERBROWSERMODEL_H

#include <QAbstractListModel>
#include <QVector>
#include <QString>

/**
 * @brief 目录浏览模型：列出当前目录下的子文件夹和图片文件
 *
 * 驱动图标网格（ThumbnailGridView）。排序规则：文件夹在前，图片在后，
 * 各自按文件名自然排序（数字感知，如 img2 < img10）。
 * 视频等非图片文件暂不显示（以后再说）。
 */
class FolderBrowserModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Roles {
        FilePathRole = Qt::UserRole + 1,  // 完整路径
        FileNameRole,                      // 仅文件名
        IsFolderRole,                      // 是否为文件夹
    };

    explicit FolderBrowserModel(QObject *parent = nullptr);

    // === QAbstractListModel 接口 ===
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // === 自定义接口 ===
    void setFolder(const QString &path);
    QString folderPath() const { return m_folderPath; }
    QString filePathAt(int index) const;
    bool isFolderAt(int index) const;
    int count() const { return m_entries.size(); }

    /** @brief 重新扫描当前目录（复制完成后由上层调用刷新） */
    void refresh();

signals:
    void folderChanged(const QString &path);

private:
    struct Entry {
        QString path;
        bool isFolder;
    };

    void scanFolder();

    QString m_folderPath;
    QVector<Entry> m_entries;
};

#endif // FOLDERBROWSERMODEL_H
