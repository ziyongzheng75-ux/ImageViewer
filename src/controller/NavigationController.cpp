#include "controller/NavigationController.h"

#include <algorithm>

// ============================================================
// 构造 / 析构
// ============================================================

NavigationController::NavigationController(ImageFileModel *model, QObject *parent)
    : QObject(parent)
    , m_model(model)
{
}

// ============================================================
// 导航
// ============================================================

void NavigationController::nextImage()
{
    if (!m_model)
        return;

    const int count = m_model->count();
    if (count <= 0 || m_currentIndex >= count - 1)
        return;

    ++m_currentIndex;
    emit indexChanged(m_currentIndex);
}

void NavigationController::previousImage()
{
    if (!m_model)
        return;

    if (m_currentIndex <= 0)
        return;

    --m_currentIndex;
    emit indexChanged(m_currentIndex);
}

void NavigationController::goToIndex(int index)
{
    if (!m_model)
        return;

    if (index < 0 || index >= m_model->count())
        return;

    if (index == m_currentIndex)
        return;

    m_currentIndex = index;
    emit indexChanged(m_currentIndex);
}

// ============================================================
// 区间选择
// ============================================================

void NavigationController::markRangeStart()
{
    if (!m_model || m_currentIndex < 0)
        return;

    m_rangeStart = m_currentIndex;
    m_rangeEnd   = -1;
    emit rangeChanged(m_rangeStart, m_rangeEnd);
}

void NavigationController::markRangeEnd()
{
    if (!m_model || m_currentIndex < 0)
        return;

    m_rangeEnd = m_currentIndex;

    // 如果起点尚未设置，自动以当前索引为起点
    if (m_rangeStart < 0)
        m_rangeStart = m_currentIndex;

    emit rangeChanged(m_rangeStart, m_rangeEnd);
}

void NavigationController::clearRange()
{
    m_rangeStart = -1;
    m_rangeEnd   = -1;
    emit rangeCleared();
}

QStringList NavigationController::rangeFilePaths() const
{
    if (!hasRange() || !m_model)
        return {};

    const int start = std::min(m_rangeStart, m_rangeEnd);
    const int end   = std::max(m_rangeStart, m_rangeEnd);

    QStringList paths;
    paths.reserve(end - start + 1);

    for (int i = start; i <= end; ++i)
        paths.append(m_model->filePathAt(i));

    return paths;
}
