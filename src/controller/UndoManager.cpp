#include "controller/UndoManager.h"

#include <QFile>
#include <QFileInfo>

UndoManager::UndoManager(QObject *parent)
    : QObject(parent)
{
}

// ============================ 记录 ============================

void UndoManager::pushCopy(const QStringList &destPaths)
{
    if (destPaths.isEmpty())
        return;
    m_stack.append(destPaths);
}

void UndoManager::clear()
{
    m_stack.clear();
}

// ============================ 撤销 ============================

void UndoManager::undo()
{
    if (m_stack.isEmpty())
        return;

    const QStringList paths = m_stack.takeLast();

    QStringList deletedPaths;
    QStringList failedPaths;
    for (const QString &path : paths) {
        // 用户可能已手动删除过该文件：不存在则静默跳过，不算失败
        if (!QFileInfo::exists(path))
            continue;
        if (QFile::remove(path))
            deletedPaths << path;
        else
            failedPaths << path;
    }

    emit undoPerformed(deletedPaths, failedPaths);
}
