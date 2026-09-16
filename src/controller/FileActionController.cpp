#include "controller/FileActionController.h"
#include "controller/UndoManager.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

#include <unistd.h>

namespace {

/**
 * @brief 递归复制文件或目录。
 *        目录先建目标目录再逐项递归；任一项失败则清理目标目录并返回 false，
 *        避免留下半成品。
 */
bool copyRecursively(const QString &srcPath, const QString &dstPath)
{
    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists())
        return false;

    if (!srcInfo.isDir())
        return QFile::copy(srcPath, dstPath);

    if (!QDir().mkpath(dstPath))
        return false;

    const QFileInfoList entries =
        QDir(srcPath).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo &entry : entries) {
        const QString name = entry.fileName();
        if (!copyRecursively(srcPath + QLatin1Char('/') + name,
                             dstPath + QLatin1Char('/') + name)) {
            QDir(dstPath).removeRecursively();   // 清理半成品
            return false;
        }
    }
    return true;
}

} // namespace

FileActionController::FileActionController(UndoManager *undoManager, QObject *parent)
    : QObject(parent)
    , m_undo(undoManager)
{
}

// ============================ 剪贴板 ============================

void FileActionController::setClipboardCopy(const QStringList &paths)
{
    m_clipboard = paths;
    m_clipboardCut = false;
    emit clipboardChanged(!m_clipboard.isEmpty());
}

void FileActionController::setClipboardCut(const QStringList &paths)
{
    m_clipboard = paths;
    m_clipboardCut = true;
    emit clipboardChanged(!m_clipboard.isEmpty());
}

// ============================ 粘贴 ============================

void FileActionController::paste(const QString &targetDir)
{
    if (m_clipboard.isEmpty())
        return;
    if (targetDir.isEmpty() || !QDir(targetDir).exists()) {
        emit opMessage(QStringLiteral("粘贴失败：目标目录不存在"), 5000);
        return;
    }

    QStringList copiedDests;      // 粘贴产生的新文件（撤销：删除）
    QStringList copiedSources;    // 对应源文件（剪切模式撤销：移回）
    QStringList removedSources;   // 剪切模式删掉的源
    int skipped = 0;

    for (const QString &srcPath : m_clipboard) {
        const QFileInfo srcInfo(srcPath);
        if (!srcInfo.exists()) {
            ++skipped;
            continue;
        }
        const QString destPath =
            targetDir + QLatin1Char('/') + srcInfo.fileName();

        // 源与目标相同、或目标已有同名文件 → 跳过（不覆盖用户文件）
        if (QDir::cleanPath(srcPath) == QDir::cleanPath(destPath)
            || QFileInfo::exists(destPath)) {
            ++skipped;
            continue;
        }

        if (!copyRecursively(srcPath, destPath)) {
            ++skipped;
            continue;
        }

        copiedDests << destPath;
        copiedSources << srcPath;

        // 剪切模式：复制成功后删除源（目录递归删）
        if (m_clipboardCut) {
            const bool removed = srcInfo.isDir() ? QDir(srcPath).removeRecursively()
                                                 : QFile::remove(srcPath);
            if (removed)
                removedSources << srcPath;
        }
    }

    if (!copiedDests.isEmpty()) {
        if (m_clipboardCut)
            m_undo->pushMoveBackUndo(copiedDests, copiedSources);
        else
            m_undo->pushDeleteUndo(copiedDests);

        emit pathsAdded(targetDir);
        if (!removedSources.isEmpty())
            emit pathsRemoved(removedSources);
    }

    const QString action = m_clipboardCut ? QStringLiteral("移动")
                                          : QStringLiteral("复制");
    emit opMessage(QStringLiteral("已%1 %2 项%3")
                       .arg(action)
                       .arg(copiedDests.size())
                       .arg(skipped > 0 ? QStringLiteral("，跳过 %1 项（重名或源已消失）")
                                              .arg(skipped)
                                        : QString()),
                   4000);

    // 粘贴后清空剪贴板（与 Finder 一致：一次粘贴即用完）
    m_clipboard.clear();
    m_clipboardCut = false;
    emit clipboardChanged(false);
}

// ============================ 删除到废纸篓 ============================

void FileActionController::deleteToTrash(const QStringList &paths)
{
    QStringList currentPaths;   // 废纸篓内的路径
    QStringList originPaths;    // 原路径
    int failed = 0;

    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists())
            continue;

        const QString trashDir = trashDirFor(path);
        if (trashDir.isEmpty() || !QDir().mkpath(trashDir)) {
            ++failed;
            continue;
        }

        const QString dest = uniquePathIn(trashDir, info.fileName());
        // 同卷 rename，快；跨卷等异常情况如实报失败
        if (!QFile::rename(path, dest)) {
            ++failed;
            continue;
        }
        currentPaths << dest;
        originPaths << QDir::cleanPath(path);
    }

    if (!currentPaths.isEmpty()) {
        m_undo->pushMoveBackUndo(currentPaths, originPaths);
        emit pathsRemoved(originPaths);
    }

    emit opMessage(QStringLiteral("已移到废纸篓 %1 项%2")
                       .arg(currentPaths.size())
                       .arg(failed > 0 ? QStringLiteral("，%1 项失败").arg(failed)
                                       : QString()),
                   4000);
}

QString FileActionController::trashDirFor(const QString &path) const
{
    // 内置卷 → ~/.Trash；外接卷 → <卷根>/.Trashes/<uid>（macOS 惯例）
    const QStorageInfo storage(QFileInfo(path).absolutePath());
    const QString root = storage.rootPath();
    if (root.isEmpty() || root == QLatin1String("/"))
        return QDir::homePath() + QStringLiteral("/.Trash");
    return root + QStringLiteral("/.Trashes/%1").arg(::getuid());
}

// ============================ 新建文件夹 ============================

void FileActionController::createFolder(const QString &parentDir, const QString &name)
{
    if (parentDir.isEmpty() || !QDir(parentDir).exists()) {
        emit opMessage(QStringLiteral("新建文件夹失败：父目录不存在"), 5000);
        return;
    }
    if (name.isEmpty() || name.contains(QLatin1Char('/'))
        || name == QLatin1String(".") || name == QLatin1String("..")) {
        emit opMessage(QStringLiteral("新建文件夹失败：名称非法"), 5000);
        return;
    }

    const QString path = parentDir + QLatin1Char('/') + name;
    if (QFileInfo::exists(path) || !QDir().mkdir(path)) {
        emit opMessage(QStringLiteral("新建文件夹失败：%1 已存在或无法创建").arg(name), 5000);
        return;
    }

    // 撤销 = 删除这个（空）文件夹
    m_undo->pushDeleteUndo({path});
    emit pathsAdded(parentDir);
    emit opMessage(QStringLiteral("已创建文件夹 %1").arg(name), 3000);
}

// ============================ 内部辅助 ============================

QString FileActionController::uniquePathIn(const QString &dir, const QString &name)
{
    QString path = dir + QLatin1Char('/') + name;
    if (!QFileInfo::exists(path))
        return path;

    // 拆成 主名 + 扩展名（".hidden" 视为无扩展名），冲突时追加 " 2"、" 3"…
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    const QString base = dot > 0 ? name.left(dot) : name;
    const QString ext  = dot > 0 ? name.mid(dot) : QString();

    for (int i = 2; ; ++i) {
        path = QStringLiteral("%1/%2 %3%4").arg(dir, base).arg(i).arg(ext);
        if (!QFileInfo::exists(path))
            return path;
    }
}
