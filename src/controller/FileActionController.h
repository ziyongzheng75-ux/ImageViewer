#ifndef FILEACTIONCONTROLLER_H
#define FILEACTIONCONTROLLER_H

#include <QObject>
#include <QString>
#include <QStringList>

class UndoManager;

/**
 * @brief 文件管理器式操作：剪贴板（复制/剪切）+ 粘贴 + 删除到废纸篓 + 新建文件夹。
 *
 * 与 FileOperationController（C 键把当前图片复制到目标筛选目录）分工不同：
 * 本类服务于浏览界面的右键菜单，操作对象是任意选中的文件/文件夹路径，
 * 目标由粘贴位置决定（自由粘贴，不绑定左右面板）。
 *
 * 所有操作产生的变化都记入 UndoManager（⌘Z 可撤销）：
 * - 粘贴/新建  → 撤销 = 删除产生的内容
 * - 剪切粘贴  → 撤销 = 移回原位置
 * - 删除到废纸篓 → 撤销 = 从废纸篓移回原位置
 *
 * 该类不做 UI，只发信号让上层刷新界面。
 */
class FileActionController : public QObject
{
    Q_OBJECT

public:
    explicit FileActionController(UndoManager *undoManager, QObject *parent = nullptr);

    // ============================ 剪贴板 ============================

    /** @brief 记录「复制」：粘贴时保留源文件 */
    void setClipboardCopy(const QStringList &paths);

    /** @brief 记录「剪切」：粘贴成功后删除源文件 */
    void setClipboardCut(const QStringList &paths);

    /** @brief 剪贴板是否有内容 */
    bool hasClipboard() const { return !m_clipboard.isEmpty(); }

    /** @brief 剪贴板是否为剪切模式 */
    bool clipboardIsCut() const { return m_clipboardCut; }

    // ============================ 操作 ============================

    /**
     * @brief 把剪贴板内容粘贴到目标目录。
     *        同名已存在、源与目标相同都会跳过；剪切模式只删除复制成功的源文件。
     *        完成后清空剪贴板并发射 pathsAdded / pathsRemoved / opMessage。
     */
    void paste(const QString &targetDir);

    /**
     * @brief 删除到废纸篓（可撤销）。
     *        内置卷 → ~/.Trash/；外接卷 → <卷根>/.Trashes/<uid>/
     */
    void deleteToTrash(const QStringList &paths);

    /**
     * @brief 在 parentDir 下新建文件夹。
     * @param name 文件夹名（为空或含 '/' 视为非法）
     */
    void createFolder(const QString &parentDir, const QString &name);

signals:
    /** @brief 剪贴板状态变化（控制各面板右键菜单里「粘贴」项的显隐） */
    void clipboardChanged(bool hasClipboard);

    /** @brief 这些路径已从原位置消失（剪切源、被删除的文件）→ 上层刷新面板 */
    void pathsRemoved(const QStringList &paths);

    /** @brief 该目录新增了内容（粘贴目标 / 新建文件夹的父目录）→ 上层刷新 */
    void pathsAdded(const QString &dir);

    /** @brief 操作结果提示（状态栏） */
    void opMessage(const QString &text, int timeoutMs);

private:
    /** @brief 废纸篓目录：按路径所在卷决定（内置卷 ~/.Trash，外接卷 .Trashes/<uid>） */
    QString trashDirFor(const QString &path) const;

    /** @brief 在 dir 下为 name 找一个不冲突的目标路径（冲突时追加 " 2"、" 3"…） */
    static QString uniquePathIn(const QString &dir, const QString &name);

    UndoManager *m_undo;
    QStringList m_clipboard;
    bool m_clipboardCut = false;
};

#endif // FILEACTIONCONTROLLER_H
