[English](README.md) | 简体中文

# obs-aud-io

基于 **audcore/aud-io (`v0.2.0`)** 无锁共享内存音频通道的 Windows OBS Studio 插件，支持 OBS 与 audcore 之间的双向低延迟音频收发：

1. **aud-io 音频输入**（`OBS_SOURCE_TYPE_INPUT`）：接收任意 `aud-io` 音频流进入 OBS，支持别名识别、实时切换源，以及源原生格式模式（由 OBS 负责重采样）或固定 `F32` 模式。
2. **aud-io 音频重定向滤镜**（`OBS_SOURCE_TYPE_FILTER`）：可挂载到任意 OBS 音频源上，将该源经过前置滤镜处理后的音频发送至 `aud-io`，并可选开启**在 OBS 中静音直通输出（仅重定向）**。
3. **aud-io 音轨 / 混音路由（音轨 1–6）**（`obs_add_raw_audio_callback`）：将 OBS 混音器的任意音轨（1–6）持续发送至 `aud-io`（即使未开播或未录制也会工作），通过菜单 **工具 -> aud-io 音轨路由...** 配置，设置会自动保存至 `tracks.json`。

## 安装方法（Windows）

从 [Releases](https://github.com/reon-nynes/obs-aud-io-plugin/releases) 页面下载最新版本的 `obs-aud-io-<版本号>-windows-x64.zip`，然后按以下步骤安装：

### 方式一：解压到 OBS Studio 安装目录（推荐，标准安装版与便携版通用）

1. 完全关闭 OBS Studio。
2. 打开 OBS Studio 的安装目录（默认路径通常为 `C:\Program Files\obs-studio`；如果使用便携版，则为 `obs64.exe` 所在目录的上两级根目录）。
3. 将 `obs-aud-io-<版本号>-windows-x64.zip` 解压并合并到该根目录中。解压后文件结构应如下：
   - `<OBS 根目录>\obs-plugins\64bit\obs-aud-io.dll`
   - `<OBS 根目录>\data\obs-plugins\obs-aud-io\locale\en-US.ini`
   - `<OBS 根目录>\data\obs-plugins\obs-aud-io\locale\zh-CN.ini`
   - `<OBS 根目录>\data\obs-plugins\obs-aud-io\locale\zh-TW.ini`
   - `<OBS 根目录>\data\obs-plugins\obs-aud-io\locale\ja-JP.ini`
4. 重新启动 OBS Studio。

### 方式二：安装到系统级 OBS 插件目录（无需修改 Program Files）

1. 完全关闭 OBS Studio。
2. 在文件资源管理器地址栏输入 `%ProgramData%\obs-studio\plugins` 并回车（若文件夹不存在则手动新建）。
3. 在其中新建 `obs-aud-io` 文件夹，并将压缩包内文件按以下结构放置：
   - `%ProgramData%\obs-studio\plugins\obs-aud-io\bin\64bit\obs-aud-io.dll`
   - `%ProgramData%\obs-studio\plugins\obs-aud-io\data\locale\*.ini`
4. 重新启动 OBS Studio。

## 使用说明

- **接收 audcore 音频**：在 OBS **来源** 面板点击 `+`，选择 **aud-io 音频输入**，在下拉列表中选择目标 `aud-io` 源即可。
- **重定向单个 OBS 音频源**：右键点击任意音频源 -> **滤镜** -> 在音频滤镜中点击 `+` 添加 **aud-io 音频重定向**，设置流名称；若不希望该声音继续进入 OBS 混音器，勾选 **在 OBS 中静音直通输出（仅重定向）**。
- **发送 OBS 音轨 / 混音**：在顶部菜单栏点击 **工具 -> aud-io 音轨路由...**，勾选需要导出的音轨（音轨 1–6），填写流名称并点击 **应用**。

## 从源码构建（Windows x64）

克隆仓库并初始化 `third_party/aud-io` 子模块：

```powershell
git clone --recursive https://github.com/reon-nynes/obs-aud-io-plugin.git
cd obs-aud-io-plugin
```

如果克隆时未加 `--recursive`：

```powershell
git submodule update --init --recursive
```

拉取 `buildspec.json` 中锁定的 OBS SDK 与 Qt6 依赖并编译：

```powershell
.\ci\setup-obs-deps.ps1
cmake --preset windows-x64 -A x64
cmake --build --preset windows-x64
cmake --install build_x64 --config RelWithDebInfo --prefix "C:/Program Files/obs-studio"
```

## 自动构建与发布

`.github/workflows/release.yml` 会在推送 `vX.X.X` 格式标签（如 `v0.1.0` 或 `v0.1.0-rc1`）时自动在 `windows-latest` 上编译 `obs-aud-io.dll`，并将插件压缩包、PDB 调试符号包及 `SHA256SUMS.txt` 上传至对应的 GitHub Release：

```powershell
git tag v0.1.0
git push origin v0.1.0
```
