#ifndef NAVIGATIONCONTROLLER_H
#define NAVIGATIONCONTROLLER_H

#include <QObject>
#include <QStringList>

#include "model/ImageFileModel.h"

/**
 * @brief 管理当前选中的照片索引，提供导航和区间选择功能。
 *
 * NavigationController 负责维护当前浏览的照片索引，
 * 支持单步导航（上一张/下一张）、跳转到指定索引，
 * 以及标记起止区间以便批量操作。
 * 该类不涉及 UI 也不涉及文件操作。
 */
class NavigationController : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造导航控制器
     * @param model  图片文件模型（不能为 nullptr）
     * @param parent Qt 父对象
     */
    explicit NavigationController(ImageFileModel *model, QObject *parent = nullptr);

    // ============================ 导航 ============================

    /** @brief 切换到下一张照片（到末尾不再前进） */
    void nextImage();

    /** @brief 切换到上一张照片（到开头不再后退） */
    void previousImage();

    /**
     * @brief 跳转到指定索引
     * @param index 目标索引；如果越界（< 0 或 >= count）则不做事
     */
    void goToIndex(int index);

    /** @brief 返回当前索引，-1 表示尚未选择任何照片 */
    int currentIndex() const { return m_currentIndex; }

    /** @brief 返回关联的图片文件模型 */
    ImageFileModel *model() const { return m_model; }

    // ========================== 区间选择 ==========================

    /** @brief 以当前索引为区间起点；如果已有区间，清空后重新开始 */
    void markRangeStart();

    /**
     * @brief 以当前索引为区间终点。
     *        如果区间起点尚未设置，自动将起点设为当前索引。
     */
    void markRangeEnd();

    /** @brief 是否已设置完整的区间（起点和终点均有效） */
    bool hasRange() const { return m_rangeStart >= 0 && m_rangeEnd >= 0; }

    /** @brief 区间起点索引 */
    int rangeStart() const { return m_rangeStart; }

    /** @brief 区间终点索引 */
    int rangeEnd() const { return m_rangeEnd; }

    /** @brief 清除区间标记 */
    void clearRange();

    /**
     * @brief 获取区间内的所有文件路径（用于批量复制）
     * @return 从起点到终点（含）的所有文件路径列表；
     *         若起点 > 终点则自动颠倒范围；
     *         若无有效区间则返回空列表。
     */
    QStringList rangeFilePaths() const;

signals:
    /** @brief 当前索引发生变化时发出 */
    void indexChanged(int newIndex);

    /** @brief 区间标记发生变化时发出（start 或 end 更新） */
    void rangeChanged(int start, int end);

    /** @brief 区间被清除时发出 */
    void rangeCleared();

private:
    ImageFileModel *m_model;
    int m_currentIndex = -1;
    int m_rangeStart   = -1;  // -1 表示未设置
    int m_rangeEnd     = -1;  // -1 表示未设置
};

#endif // NAVIGATIONCONTROLLER_H
