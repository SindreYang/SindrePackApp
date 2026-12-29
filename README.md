# Sindre Pack

Sindre Pack 是一个面向 Windows x64 的单文件制作工具。

当前可用版本使用 C++、Win32 和 MSVC 构建。核心打包逻辑与界面分离，后续可以继续使用当前 Win32 界面，也可以换成 Qt、Dear ImGui 或其他实现，而不需要重写打包核心。

## 当前功能

- 生成 x64 单文件程序
- Store 和 7z 两种打包方式
- 密码保护、隐藏运行、管理员运行、不等待
- 单实例、开机运行、自我删除和释放目录控制
- 图标和版本信息导入
- 拖放选择源目录、入口文件和资源文件
- 修改和重新封装已有单文件
- 命令行打包和修改

Enigma Virtual Box 没有接入。当前版本统一使用自有的原生 SFX 运行时。

## 构建

需要以下环境：

- Windows
- CMake 3.24 或更高版本
- Visual Studio/MSVC

构建 x64 Release 版本：

```powershell
cmake -S cpp -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release
```

生成文件位于 `build-msvc/Release/`。当前发布目标只有 x64。

## 命令行

```text
sindre-pack-gui.exe --pack <源目录> <入口相对路径> <输出文件.exe> [选项]
sindre-pack-gui.exe --modify <输入单文件.exe> <输出文件.exe> [选项]
```

常用选项包括：

```text
--store             使用 Store 模式
--no-run            解压后不运行入口
--hidden            隐藏运行
--admin             请求管理员权限
--startup           开机运行
--keep-release      保留释放目录
--single-instance   限制单实例
--open-release      运行后打开释放目录
--hide-dir          隐藏释放目录
--hide-files        隐藏释放文件
--readonly          释放文件设置为只读
--password <文本>   设置密码
```

## 目录结构

```text
cpp/       C++ 应用和打包核心
docs/      架构说明和界面设计方向
runtime/   随仓库提供的 x64 7z 运行时
```

## 界面方向

当前 Win32 界面是可用基线。后续视觉重构采用 `SindreQtStyle` 作为风格概念，表示配色、间距、字体、控件状态和布局规则，不表示必须使用 Qt。

具体实现可以选择 Qt Widgets、Dear ImGui 或继续使用 Win32。详细说明见 [`docs/UI_DIRECTION.md`](docs/UI_DIRECTION.md)。

## 许可证

项目代码使用 MIT License。`runtime/` 中的 7z 组件保留其随附授权和 NOTICE 文件。
