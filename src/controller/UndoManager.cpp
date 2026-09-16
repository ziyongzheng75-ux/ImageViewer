#include "controller/UndoManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

UndoManager::UndoManager(QObject *parent)
    : QObject(parent)
{
}

// ============================ 记录 ============================

void UndoManager::pushDeleteUndo(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    UndoStep step;
    step.type = UndoStep::Type::DeletePaths;
    step.paths = paths;
    m_stack.append(step);
}

void UndoManager::pushMoveBackUndo(const QStringList &currentPaths,
                                   const QStringList &originPaths)
{
    if (currentPaths.isEmpty() || currentPaths.size() != originPaths.size())
        return;
    UndoStep step;
    step.type = UndoStep::Type::MoveBack;
    step.paths = currentPaths;
    step.origins = originPaths;
    m_stack.append(step);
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

    const UndoStep step = m_stack.takeLast();

    QStringList changedPaths;
    QStringList failedPaths;

    if (step.type == UndoStep::Type::DeletePaths) {
        for (const QString &path : step.paths) {
            // 用户可能已手动删除过：不存在则静默跳过，不算失败
            if (!QFileInfo::exists(path))
                continue;
            // 目录用 rmdir：非空目录会失败（不递归强删用户的文件）
            const bool ok = QFileInfo(path).isDir() ? QDir().rmdir(path)
                                                    : QFile::remove(path);
            if (ok)
                changedPaths << path;
            else
                failedPaths << path;
        }
    } else {   // MoveBack：移回原位
        for (int i = 0; i < step.paths.size(); ++i) {
            const QString &from = step.paths.at(i);
            const QString &to = step.origins.at(i);
            if (!QFileInfo::exists(from))
                continue;
            if (QFileInfo::exists(to)) {   // 原位已被占用，不覆盖
                failedPaths << from;
                continue;
            }
            if (QFile::rename(from, to)) {
                changedPaths << to << from;   // 原位恢复 + 原处不再有
            } else {
                failedPaths << from;
            }
        }
    }

    emit undoPerformed(changedPaths, failedPaths);
}
