#ifndef FILEOPERATIONCONTROLLER_H
#define FILEOPERATIONCONTROLLER_H

#include <QObject>
#include <QString>

class ImageFileModel;
class AppConfig;
class UndoManager;

/**
 * @brief 管理照片复制到筛选文件夹的操作。
 *
 * FileOperationController 负责将照片从源文件夹复制到用户指定的
 * 目标筛选文件夹，支持单张复制和区间批量复制。
 * 每次复制成功的文件记入撤销栈（一步 = 一次复制操作，单张或整段区间），
 * 供 Cmd/Ctrl+Z 撤回。
 * 该类不涉及 UI 也不涉及键盘事件。
 */
class FileOperationController : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造文件操作控制器
     * @param model        图片文件模型（不能为 nullptr）
     * @param config       应用配置（不能为 nullptr）
     * @param undoManager  撤销栈（不能为 nullptr；复制成功时入栈）
     * @param parent       Qt 父对象
     */
    explicit FileOperationController(ImageFileModel *model, AppConfig *config,
                                     UndoManager *undoManager,
                                     QObject *parent = nullptr);

    // ============================ 复制操作 ============================

    /**
     * @brief 复制单张照片到目标文件夹。
     *        如果目标文件已存在则跳过，不覆盖。
     * @param index 要复制的照片在模型中的索引
     * @return true 表示复制成功，false 表示失败或跳过
     * @note 复制结果通过 fileCopied / copyFailed 信号通知。
     */
    bool copySingle(int index);

    /**
     * @brief 复制区间内所有照片到目标文件夹。
     *        失败的文件计入 failedCount，继续处理下一张。
     * @param startIndex 起始索引（含）
     * @param endIndex   结束索引（含）
     * @return 成功复制的照片数量
     * @note 批量过程中会先后发射 batchCopyStarted、batchCopyProgress
     *       和 batchCopyFinished 信号。
     */
    int copyRange(int startIndex, int endIndex);

    // ============================ 目标文件夹 ============================

    /** @brief 设置目标文件夹路径，同时更新 AppConfig */
    void setTargetFolder(const QString &path);

    /**
     * @brief 获取目标文件夹路径。
     *        优先从 AppConfig 读取，若为空则返回内部缓存值。
     * @return 目标文件夹路径
     */
    QString targetFolder() const;

signals:
    /** @brief 单张照片复制成功时发射 */
    void fileCopied(const QString &sourcePath, const QString &destPath);

    /** @brief 单张照片复制失败时发射（含跳过等非异常情形） */
    void copyFailed(const QString &sourcePath, const QString &error);

    /** @brief 批量复制开始时发射 */
    void batchCopyStarted(int totalCount);

    /** @brief 批量复制进度，每复制完一张发射一次（含成功和失败） */
    void batchCopyProgress(int currentCount);

    /** @brief 批量复制完成时发射 */
    void batchCopyFinished(int succeededCount, int failedCount);

private:
    /**
     * @brief 实际执行单张复制的内部方法。
     *        不发射信号，供 copyRange 调用。
     * @param sourcePath 源文件完整路径
     * @return true 表示复制成功，false 表示失败
     */
    bool copyFileInternal(const QString &sourcePath);

    ImageFileModel *m_model;
    AppConfig      *m_config;
    UndoManager    *m_undo;
    QString         m_targetFolder;
};

#endif // FILEOPERATIONCONTROLLER_H
