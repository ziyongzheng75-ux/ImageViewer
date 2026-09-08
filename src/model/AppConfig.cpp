#include "AppConfig.h"
#include <QSettings>

// QSettings 组织名称 —— 配置文件写入 ~/.config/ImageViewer/
static constexpr const char *kOrganization = "ImageViewer";
static constexpr const char *kApplication  = "ImageViewer";

// 配置键名
static constexpr const char *kKeySourceFolder     = "sourceFolder";
static constexpr const char *kKeyTargetFolder     = "targetFolder";
static constexpr const char *kKeyWindowGeometry   = "windowGeometry";
static constexpr const char *kKeyWindowState      = "windowState";
static constexpr const char *kKeySplitterState    = "splitterState";
static constexpr const char *kKeyRightCollapsed   = "rightPanelCollapsed";
static constexpr const char *kKeyIconZoom         = "iconZoom";
static constexpr const char *kKeyListZoomLevel    = "listZoomLevel";
static constexpr const char *kKeyBrowseMode       = "browseMode";

AppConfig::AppConfig(QObject *parent)
    : QObject(parent)
{
}

// ---- sourceFolder ----

QString AppConfig::sourceFolder() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeySourceFolder).toString();
}

void AppConfig::setSourceFolder(const QString &path)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeySourceFolder, path);
}

// ---- targetFolder ----

QString AppConfig::targetFolder() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyTargetFolder).toString();
}

void AppConfig::setTargetFolder(const QString &path)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyTargetFolder, path);
}

// ---- windowGeometry ----

QByteArray AppConfig::windowGeometry() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyWindowGeometry).toByteArray();
}

void AppConfig::setWindowGeometry(const QByteArray &geometry)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyWindowGeometry, geometry);
}

// ---- windowState ----

QByteArray AppConfig::windowState() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyWindowState).toByteArray();
}

void AppConfig::setWindowState(const QByteArray &state)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyWindowState, state);
}

// ---- splitterState ----

QByteArray AppConfig::splitterState() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeySplitterState).toByteArray();
}

void AppConfig::setSplitterState(const QByteArray &state)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeySplitterState, state);
}

// ---- rightPanelCollapsed ----

bool AppConfig::rightPanelCollapsed() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyRightCollapsed, false).toBool();
}

void AppConfig::setRightPanelCollapsed(bool collapsed)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyRightCollapsed, collapsed);
}

// ---- iconZoom ----

double AppConfig::iconZoom() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyIconZoom, 1.0).toDouble();
}

void AppConfig::setIconZoom(double zoom)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyIconZoom, zoom);
}

// ---- listZoomLevel ----

int AppConfig::listZoomLevel() const
{
    QSettings settings(kOrganization, kApplication);
    return qBound(1, settings.value(kKeyListZoomLevel, 1).toInt(), 3);
}

void AppConfig::setListZoomLevel(int level)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyListZoomLevel, qBound(1, level, 3));
}

// ---- browseMode ----

bool AppConfig::browseModeIsGrid() const
{
    QSettings settings(kOrganization, kApplication);
    return settings.value(kKeyBrowseMode, QStringLiteral("grid")).toString()
           != QStringLiteral("list");
}

void AppConfig::setBrowseModeIsGrid(bool grid)
{
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kKeyBrowseMode,
                      grid ? QStringLiteral("grid") : QStringLiteral("list"));
}
