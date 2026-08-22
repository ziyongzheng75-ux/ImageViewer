#ifndef METADATAOVERLAY_H
#define METADATAOVERLAY_H

#include <QWidget>
#include <QString>

#include "../model/MetadataReader.h"

class QPaintEvent;

/**
 * @brief EXIF 信息半透明覆盖层
 *
 * 作为 MainPreview 的子 widget 放置在左下角，显示光圈、快门、ISO 等拍摄参数。
 * 支持三档循环显示模式：Off（不显示）、Brief（一行概要）、Detailed（两行详情）。
 * 半透明深色背景、圆角、点击穿透。
 */
class MetadataOverlay : public QWidget
{
    Q_OBJECT

public:
    /// 显示模式枚举
    enum Mode {
        Off,       ///< 不显示任何内容
        Brief      ///< 相机型号、光圈、快门、ISO、焦距、拍摄时间（一行）
    };

    explicit MetadataOverlay(QWidget *parent = nullptr);

    /// 设置要显示的元数据，自动触发布局更新
    void setMetadata(const PhotoMetadata &metadata);

    /// 切换显示模式，自动触发布局更新
    void setMode(Mode mode);

    /// 返回当前显示模式
    Mode mode() const { return m_mode; }

    /// Off -> Brief -> Detailed -> Off 循环切换
    void cycleMode();

protected:
    void paintEvent(QPaintEvent *event) override;

    /// 监听父控件 resize 事件以重新定位
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    /// 根据当前模式和数据重新计算自身位置与大小
    void reposition();

    /// 组装显示文本
    QString buildBriefText() const;

    PhotoMetadata m_metadata;
    Mode m_mode = Off;
};

#endif // METADATAOVERLAY_H
