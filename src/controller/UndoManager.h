#ifndef UNDOMANAGER_H
#define UNDOMANAGER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QList>

/**
 * @brief 文件操作撤销栈（Cmd/Ctrl+Z）。
 *
 * 纯栈逻辑：不依赖 UI 与文件模型，只认路径。一次用户操作
 * （复制一批、粘贴一批、删除一批、新建一个文件夹）作为一步入栈。
 *
 * 两种步骤类型覆盖全部文件操作：
 * - DeletePaths：撤销 = 删除这些路径（复制出来的文件、新建的空文件夹）
 * - MoveBack：撤销 = 把 currentPaths 里的项移回 origins 原位置
 *   （剪切粘贴、删除到废纸篓）
 *
 * 记录由各文件操作 controller 负责（它们才知道产生的路径）；
 * UndoManager 只提供 push / undo / clear。
 */
class UndoManager : public QObject
{
    Q_OBJECT

public:
    explicit UndoManager(QObject *parent = nullptr);

    /**
     * @brief 记录一步「撤销 = 删除这些路径」的操作
     *        （复制/粘贴产生的文件、新建的文件夹）
     */
    void pushDeleteUndo(const QStringList &paths);

    /**
     * @brief 记录一步「撤销 = 移回原处」的操作
     * @param currentPaths 文件当前所在位置（废纸篓内 / 粘贴目标）
     * @param originPaths  原始位置，与 currentPaths 一一对应
     */
    void pushMoveBackUndo(const QStringList &currentPaths,
                          const QStringList &originPaths);

    /** @brief 是否有可撤销的操作 */
    bool canUndo() const { return !m_stack.isEmpty(); }

    /** @brief 清空撤销栈 */
    void clear();

public slots:
    /**
     * @brief 撤销栈顶一步。
     *        DeletePaths：删除文件；目录用 rmdir，非空目录删除失败（不递归强删）。
     *        MoveBack：rename 移回原位；原位已被占用则失败。
     *        执行完毕发射 undoPerformed 汇总结果。
     */
    void undo();

signals:
    /**
     * @brief 一步撤销执行完毕
     * @param changedPaths 发生变化的路径（DeletePaths：被删除的路径；
     *                     MoveBack：移回的目标与原位置 —— 用于缓存失效与列表刷新）
     * @param failedPaths  撤销失败的路径
     */
    void undoPerformed(const QStringList &changedPaths,
                       const QStringList &failedPaths);

private:
    /** @brief 一步撤销操作 */
    struct UndoStep {
        enum class Type {
            DeletePaths,   // paths = 待删除的路径
            MoveBack       // paths = 当前位置，origins = 原始位置（一一对应）
        };
        Type type = Type::DeletePaths;
        QStringList paths;
        QStringList origins;
    };

    QList<UndoStep> m_stack;   // 栈顶 = 最近一步
};

#endif // UNDOMANAGER_H
