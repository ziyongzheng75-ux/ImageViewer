#ifndef UNDOMANAGER_H
#define UNDOMANAGER_H

#include <QObject>
#include <QStringList>

/**
 * @brief 文件操作撤销栈（Cmd/Ctrl+Z）。
 *
 * 纯栈逻辑：不依赖 UI 与文件模型。一次复制操作（单张或区间批量）
 * 作为一步入栈，撤回时删除该步记录的所有目标文件。
 *
 * 记录由各文件操作 controller 负责（它们才知道目标路径）；
 * UndoManager 只提供 push / undo / clear。未来新增删除/移动等
 * 操作时可复用同一栈 —— Cmd+Z 入口不变。
 */
class UndoManager : public QObject
{
    Q_OBJECT

public:
    explicit UndoManager(QObject *parent = nullptr);

    /** @brief 记录一步复制操作：destPaths 为目标文件完整路径（空列表忽略） */
    void pushCopy(const QStringList &destPaths);

    /** @brief 是否有可撤销的操作 */
    bool canUndo() const { return !m_stack.isEmpty(); }

    /** @brief 清空撤销栈（如切换会话场景） */
    void clear();

public slots:
    /**
     * @brief 撤销栈顶一步：删除其中每个存在的文件。
     *        文件已不存在（被手动删除过）则静默跳过。
     *        执行完毕发射 undoPerformed 汇总结果。
     */
    void undo();

signals:
    /** @brief 一步撤销执行完毕：deletedPaths = 实际删除成功，failedPaths = 删除失败 */
    void undoPerformed(const QStringList &deletedPaths,
                       const QStringList &failedPaths);

private:
    QList<QStringList> m_stack;   // 栈顶 = 最近一步（元素为一步内复制的目标文件列表）
};

#endif // UNDOMANAGER_H
