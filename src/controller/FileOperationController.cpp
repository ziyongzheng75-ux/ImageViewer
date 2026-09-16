#include "controller/FileOperationController.h"
#include "controller/UndoManager.h"
#include "model/ImageFileModel.h"
#include "model/AppConfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

FileOperationController::FileOperationController(ImageFileModel *model,
                                                 AppConfig *config,
                                                 UndoManager *undoManager,
                                                 QObject *parent)
    : QObject(parent)
    , m_model(model)
    , m_config(config)
    , m_undo(undoManager)
{
    // 从 AppConfig 中恢复目标文件夹路径
    m_targetFolder = m_config->targetFolder();
}

// ============================ 复制操作 ============================

bool FileOperationController::copySingle(int index)
{
    if (!m_model || index < 0 || index >= m_model->count()) {
        return false;
    }

    const QString sourcePath = m_model->filePathAt(index);
    if (sourcePath.isEmpty()) {
        emit copyFailed(sourcePath,
                        QStringLiteral("Source file path is empty"));
        return false;
    }

    const QFileInfo fi(sourcePath);
    const QString destPath = m_targetFolder + QLatin1Char('/') + fi.fileName();

    // 目标文件已存在，跳过并报告失败原因
    if (QFileInfo::exists(destPath)) {
        const QString error =
            QStringLiteral("Target file already exists: %1").arg(destPath);
        emit copyFailed(sourcePath, error);
        return false;
    }

    if (!copyFileInternal(sourcePath)) {
        emit copyFailed(sourcePath,
                        QStringLiteral("Failed to copy file"));
        return false;
    }

    emit fileCopied(sourcePath, destPath);
    // 只有真正复制成功的文件才入栈（目标已存在被跳过的不入栈）
    m_undo->pushDeleteUndo({destPath});
    return true;
}

int FileOperationController::copyRange(int startIndex, int endIndex)
{
    if (!m_model || m_model->count() == 0) {
        return 0;
    }

    // 规范化区间边界
    if (startIndex > endIndex) {
        std::swap(startIndex, endIndex);
    }
    if (startIndex < 0) {
        startIndex = 0;
    }
    if (endIndex >= m_model->count()) {
        endIndex = m_model->count() - 1;
    }
    if (startIndex > endIndex) {
        return 0;
    }

    const int totalCount = endIndex - startIndex + 1;
    emit batchCopyStarted(totalCount);

    int succeededCount = 0;
    int failedCount    = 0;
    QStringList copiedPaths;   // 本步实际复制成功的文件（整段区间 = 一步撤销）

    for (int i = startIndex; i <= endIndex; ++i) {
        const QString sourcePath = m_model->filePathAt(i);

        if (sourcePath.isEmpty()) {
            ++failedCount;
        } else {
            try {
                if (copyFileInternal(sourcePath)) {
                    ++succeededCount;
                    copiedPaths << (m_targetFolder + QLatin1Char('/')
                                    + QFileInfo(sourcePath).fileName());
                } else {
                    ++failedCount;
                }
            } catch (...) {
                // 捕获任何意外异常，确保后续文件继续处理
                ++failedCount;
            }
        }

        // 每处理完一张发射一次进度信号
        const int processedCount = (i - startIndex) + 1;
        emit batchCopyProgress(processedCount);
    }

    emit batchCopyFinished(succeededCount, failedCount);
    m_undo->pushDeleteUndo(copiedPaths);
    return succeededCount;
}

// ============================ 目标文件夹 ============================

void FileOperationController::setTargetFolder(const QString &path)
{
    m_targetFolder = path;
    if (m_config) {
        m_config->setTargetFolder(path);
    }
}

QString FileOperationController::targetFolder() const
{
    const QString configPath = m_config ? m_config->targetFolder() : QString();
    if (!configPath.isEmpty()) {
        return configPath;
    }
    return m_targetFolder;
}

// ============================ 内部方法 ============================

bool FileOperationController::copyFileInternal(const QString &sourcePath)
{
    if (sourcePath.isEmpty()) {
        return false;
    }

    // 确保目标文件夹存在
    QDir dir;
    if (!dir.mkpath(m_targetFolder)) {
        return false;
    }

    const QFileInfo fi(sourcePath);
    const QString destPath = m_targetFolder + QLatin1Char('/') + fi.fileName();

    // 若目标文件已存在，跳过（不覆盖）
    if (QFileInfo::exists(destPath)) {
        return false;
    }

    return QFile::copy(sourcePath, destPath);
}
