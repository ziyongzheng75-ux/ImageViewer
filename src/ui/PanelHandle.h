#ifndef PANELHANDLE_H
#define PANELHANDLE_H

#include <QWidget>

/**
 * @brief 折叠手柄条（Lightroom 式边缘条）
 *
 * 固定在窗口最右边缘的窄竖条，只负责展开/收起右侧面板：
 * - 右面板可见（展开）时：三角形尖朝右 ▶（点击 → 收起）
 * - 右面板隐藏（收起）时：三角形尖朝左 ◀（点击 → 展开）
 *
 * 调宽由 QSplitter 的分界 bar 负责，本组件不承担拖拽。
 * 单击判定：按下与抬起位移很小视为点击。
 */
class PanelHandle : public QWidget
{
    Q_OBJECT

public:
    explicit PanelHandle(QWidget *parent = nullptr);

    /** @brief 同步面板可见状态，决定三角形方向 */
    void setExpanded(bool expanded);

signals:
    /** @brief 单击手柄 */
    void clicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    bool m_expanded = true;
    bool m_pressed = false;
    bool m_hovered = false;
    QPoint m_pressPos;
};

#endif // PANELHANDLE_H
