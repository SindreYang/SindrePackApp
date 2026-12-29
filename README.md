# Sindre Pack

Sindre Pack 是一个面向 Windows x64 的单文件制作工具。

当前可用版本使用 C++、Qt 5 Widgets 和 MSVC 构建。界面与打包核心分离，界面使用 Qt 布局和样式表实现。

## 当前功能

- 生成 x64 单文件程序
- Store 和 7z 两种打包方式
- 密码保护、隐藏运行、管理员运行、不等待
- 单实例、开机运行、自我删除和释放目录控制
- 图标和版本信息导入
- 拖放选择源目录、入口文件和资源文件
- 修改和重新封装已有单文件
- Qt 图形界面中的提取、修改和重新封装

Enigma Virtual Box 没有接入。当前版本统一使用自有的原生 SFX 运行时。

## 构建

需要以下环境：

- Windows
- CMake 3.24 或更高版本
- Visual Studio/MSVC
- Qt 5.15 Widgets，路径通过 `CMAKE_PREFIX_PATH` 指定

构建 x64 Release 版本：

```powershell
cmake -S cpp -B build-msvc -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/5.15.2/msvc2019_64
cmake --build build-msvc --config Release
```

生成文件位于 `build-msvc/Release/`。当前发布目标只有 x64。

## 目录结构

```text
cpp/       C++ 应用和打包核心
docs/      架构说明和界面设计方向
runtime/   随仓库提供的 x64 7z 运行时
```

## 界面

默认界面只显示快速制作区域。高级设置使用标签页组织制作参数、运行方式、释放策略、密码限制、闪屏弹窗、图标版本和配置管理。详细说明见 [`docs/UI_DIRECTION.md`](docs/UI_DIRECTION.md)。

### 快速制作

![Sindre Pack 快速制作界面](docs/images/main-ui.png)

### 高级设置

高级设置按功能分为多个标签页，制作参数、运行方式、释放策略、密码限制、闪屏弹窗、图标版本和配置管理分别独立组织。

![Sindre Pack 图标和版本设置](docs/images/advanced-icon-version.png)

## 许可证

项目代码使用 MIT License。`runtime/` 中的 7z 组件保留其随附授权和 NOTICE 文件。
