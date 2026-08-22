# ImageViewer — 项目计划

## 项目概述

摄影爱好者用的桌面图片浏览器，支持尼康 NEF 等 RAW 格式，用于快速筛选照片。

**技术栈：** C++17 + Qt6 (QWidget) + libraw + exiv2 + CMake

---

## 架构

```
UI Layer                    Controller Layer          Model Layer
┌──────────────┐           ┌──────────────────┐      ┌──────────────────┐
│ MainWindow    │           │ NavigationCtrl    │      │ ImageFileModel   │
│  ├─ Thumbnail │ ◄─────── │ FileOperationCtrl │ ──►  │ ImageProvider    │
│  │   Strip    │           └──────────────────┘      │ MetadataReader   │
│  ├─ MainPreview│                                     │ AppConfig        │
│  └─ Metadata  │                                     └──────────────────┘
│    Overlay    │
└──────────────┘
```

依赖方向（单向）：`UI → Controller → Model`，禁止反向依赖。

---

## 功能（P0 = 核心 / P1 = 增强 / P2 = 可选）

| 功能 | 优先级 | 状态 |
|------|--------|------|
| RAW/通用图片格式支持 | P0 | ✅ libraw + QImageReader |
| 扫描文件夹、文件列表 | P0 | ✅ ImageFileModel |
| NEF 快速预览（JPEG 内嵌） | P0 | ✅ ImageProvider::quickThumbnail |
| NEF 完整 RAW 解码（异步） | P0 | ✅ ImageProvider::requestFullImage |
| 全分辨率图片缓存 | P0 | ✅ ImageProvider cache |
| 底部序列缩略图（filmstrip） | P0 | ⬜ |
| 主预览大图（缩放 + 拖拽） | P0 | ⬜ |
| EXIF 信息覆盖层（I 键切换） | P0 | ⬜ |
| 快捷键：单张复制到筛选文件夹 | P0 | ⬜ |
| 快捷键：区间批量复制（Ctrl+I / O） | P0 | ⬜ |
| 配置持久化（记住文件夹路径） | P0 | ⬜ |
| — | — | — |
| 多目标文件夹（1→精选, 2→待修） | P1 | ⬜ |
| 快捷键可配置 | P1 | ⬜ |
| 已复制标记 | P2 | ⬜ |
| 星级评分 | P2 | ⬜ |

---

## 模块清单（按依赖顺序排列）

### Model 层（已完成 ✅）

| 模块 | 文件 | 职责 |
|------|------|------|
| ImageFileModel | `src/model/ImageFileModel.h/.cpp` | 扫描文件夹，维护图片文件列表，QAbstractListModel |
| ImageProvider | `src/model/ImageProvider.h/.cpp` | 两级解码：快速 JPEG 预览(sync) + 完整 RAW(async) |

### 待开发（按执行顺序排列）

#### 🔵 第一轮（可并行）

| # | 模块 | 文件 | 依赖 | 预估 | 状态 |
|---|------|------|------|------|------|
| 1 | **AppConfig** | `src/model/AppConfig.h/.cpp` | 无 | ~50行 | ✅ |
| 2 | **MetadataReader** | `src/model/MetadataReader.h/.cpp` | exiv2 | ~280行 | ✅ |
| 3 | **ThumbnailStrip** | `src/ui/ThumbnailStrip.h/.cpp` | ImageFileModel + ImageProvider | ~380行 | ✅ |
| 4 | **MainPreview** | `src/ui/MainPreview.h/.cpp` | ImageProvider | ~255行 | ✅ |
| 5 | **MetadataOverlay** | `src/ui/MetadataOverlay.h/.cpp` | exiv2 | ~190行 | ✅ |

#### 🟡 第二轮（需等第一轮完成）

| # | 模块 | 文件 | 依赖 |
|---|------|------|------|
| 6 | **NavigationController** | `src/controller/NavigationController.h/.cpp` | ImageFileModel | ✅ |
| 7 | **FileOperationController** | `src/controller/FileOperationController.h/.cpp` | ImageFileModel, AppConfig | ✅ |

#### 🟢 第三轮（组装）

| # | 模块 | 文件 | 依赖 |
|---|------|------|------|
| 7 | **MainWindow** | `src/ui/MainWindow.h/.cpp` | 所有 UI 组件 + Controllers |
| 8 | **main.cpp** 更新 | — | MainWindow |

---

## 界面布局

```
┌─────────────────────────────────────────┐
│           主预览大图                      │
│     (缩放/拖拽/EXIF 覆盖层)              │
│                                         │
│                                         │
├─────────────────────────────────────────┤
│  ◀ ██ ██ ██ ██ ██ ██ ██ ██ ██ ██ ▶   │  ← 底部序列缩略图
└─────────────────────────────────────────┘
```

---

## 项目目录

```
ImageViewer/
├── CMakeLists.txt
├── PLAN.md                ← 本文件
├── src/
│   ├── main.cpp
│   ├── model/
│   │   ├── ImageFileModel.h / .cpp   ✅
│   │   ├── ImageProvider.h / .cpp    ✅
│   │   ├── AppConfig.h / .cpp        ⬜
│   │   └── MetadataReader.h / .cpp   ⬜
│   ├── controller/
│   │   ├── NavigationController.h / .cpp    ⬜
│   │   └── FileOperationController.h / .cpp  ⬜
│   └── ui/
│       ├── ThumbnailStrip.h / .cpp    ⬜
│       ├── MainPreview.h / .cpp       ⬜
│       ├── MetadataOverlay.h / .cpp   ⬜
│       └── MainWindow.h / .cpp        ⬜
├── resources/
├── build/
└── deprecated/
```

---

## 编译与运行

```bash
cd ~/Desktop/workspace/ImageViewer
rm -rf build
cmake -B build -DCMAKE_PREFIX_PATH="$HOME/miniconda3" -DQT_HOST_PATH="$HOME/miniconda3"
cmake --build build
./build/ImageViewer
```

---

## Agent 分派计划

### 第一轮（4 个并行）

| Agent | 模块 | 产出文件 |
|-------|------|----------|
| A | AppConfig | `src/model/AppConfig.h/.cpp` + CMakeLists.txt 更新 |
| B | ThumbnailStrip | `src/ui/ThumbnailStrip.h/.cpp` + CMakeLists.txt |
| C | MainPreview | `src/ui/MainPreview.h/.cpp` + CMakeLists.txt |
| D | MetadataOverlay + MetadataReader | `src/ui/MetadataOverlay.h/.cpp` + `src/model/MetadataReader.h/.cpp` + CMakeLists.txt |

每个 agent 完成后由我 review → 你确认 → 合入主分支。

### 第二轮

| Agent | 模块 | 产出 |
|-------|------|------|
| E | NavigationController | `src/controller/NavigationController.h/.cpp` |
| F | FileOperationController | `src/controller/FileOperationController.h/.cpp` |

### 第三轮

| Agent | 模块 | 产出 |
|-------|------|------|
| G | MainWindow + 主流程 | `src/ui/MainWindow.h/.cpp`, 更新 CMakeLists.txt 和 main.cpp |
