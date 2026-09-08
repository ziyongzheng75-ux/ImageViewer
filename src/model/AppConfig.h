#ifndef APPCONFIG_H
#define APPCONFIG_H

#include <QObject>
#include <QString>
#include <QByteArray>

/**
 * @brief 应用配置持久化类
 *
 * 使用 QSettings 将配置存储到 ~/.config/ImageViewer/ 下，
 * 管理窗口状态、文件夹路径等用户偏好。
 */
class AppConfig : public QObject
{
    Q_OBJECT

public:
    explicit AppConfig(QObject *parent = nullptr);

    /// 上次打开的源文件夹路径
    QString sourceFolder() const;
    void setSourceFolder(const QString &path);

    /// 筛选目标文件夹路径
    QString targetFolder() const;
    void setTargetFolder(const QString &path);

    /// 窗口位置和大小
    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &geometry);

    /// 窗口状态（工具栏、停靠面板等可见性）
    QByteArray windowState() const;
    void setWindowState(const QByteArray &state);

    /// 左右分栏的尺寸状态（QSplitter::saveState）
    QByteArray splitterState() const;
    void setSplitterState(const QByteArray &state);

    /// 右侧面板是否处于折叠状态
    bool rightPanelCollapsed() const;
    void setRightPanelCollapsed(bool collapsed);

    /// 图标网格缩放级别（1.0 = 基准尺寸，范围 0.5~2.0）
    double iconZoom() const;
    void setIconZoom(double zoom);

    /// 列表模式缩放级别（1~3，1 = 最细行距）
    int listZoomLevel() const;
    void setListZoomLevel(int level);

    /// 浏览模式：网格（true）/ 列表（false）
    bool browseModeIsGrid() const;
    void setBrowseModeIsGrid(bool grid);
};

#endif // APPCONFIG_H
