cmake_minimum_required(VERSION 3.22)
project(ImageViewer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)  # Qt 自动生成 moc 文件

# === 第三方库路径 ===
# Qt6 / libraw / exiv2 都在 conda 环境里
list(APPEND CMAKE_PREFIX_PATH "$ENV{HOME}/miniconda3")

# === Qt6 ===
find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent)

# === exiv2 ===
find_package(exiv2 REQUIRED)

# === libraw（conda 的 libraw 没有 CMake Config，手动指定）===
set(LibRaw_INCLUDE_DIR "$ENV{HOME}/miniconda3/include")
set(LibRaw_LIBRARY "$ENV{HOME}/miniconda3/lib/libraw_r.dylib")

# === 源文件 ===
add_executable(ImageViewer
    src/main.mm
    src/model/ImageFileModel.cpp
    src/model/ImageProvider.cpp
    src/model/AppConfig.cpp
    src/model/MetadataReader.cpp
    src/model/FolderBrowserModel.cpp
    src/model/ExifFileSystemModel.cpp
    src/ui/ThumbnailStrip.cpp
    src/ui/MainPreview.cpp
    src/ui/MetadataOverlay.cpp
    src/ui/ViewerWidget.cpp
    src/ui/ThumbnailGridView.cpp
    src/ui/DirectoryPanel.cpp
    src/ui/MainWindow.cpp
    src/ui/PanelHandle.cpp
    src/controller/NavigationController.cpp
    src/controller/FileOperationController.cpp
    src/controller/UndoManager.cpp
    src/controller/FileActionController.cpp
)

# === 链接库 ===
target_include_directories(ImageViewer PRIVATE
    ${LibRaw_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(ImageViewer PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Exiv2::exiv2lib
    ${LibRaw_LIBRARY}
)

# conda 的 Qt6 依赖 AGL.framework（macOS 15 及之前的内置框架）
# macOS 26+ 中 AGL 已从默认 SDK 移除，手动从旧 SDK 路径引入
target_link_options(ImageViewer PRIVATE
    "-F/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk/System/Library/Frameworks"
    -framework AGL
)
