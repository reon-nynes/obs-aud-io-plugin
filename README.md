English | [简体中文](README.zh-CN.md)

# obs-aud-io

Windows OBS Studio plugin integrating **audcore/aud-io (`v0.2.0`)** lock-free shared-memory audio I/O:

1. **aud-io Audio Input Source** (`OBS_SOURCE_TYPE_INPUT`): Receives any `aud-io` stream into OBS with alias-aware discovery, live source switching, and optional native-format mode (letting OBS handle resampling) or fixed `F32` mode.
2. **aud-io Audio Redirect Filter** (`OBS_SOURCE_TYPE_FILTER`): Attaches to any OBS audio source to send its post-filter audio to `aud-io`, with an optional **Mute passthrough in OBS (redirect only)** toggle.
3. **aud-io Track / Mix Router (Tracks 1–6)** (`obs_add_raw_audio_callback`): Sends any OBS mixer track (`1–6`) to `aud-io` continuously (even when not streaming or recording), configurable via **Tools -> aud-io Track Router...** and persisted to `tracks.json`.

## Installation (Windows)

Download the latest `obs-aud-io-<version>-windows-x64.zip` from the [Releases](https://github.com/reon-nynes/obs-aud-io-plugin/releases) page.

### Option 1: Extract into your OBS Studio folder (Recommended)

1. Close OBS Studio completely.
2. Locate your OBS Studio root directory (by default `C:\Program Files\obs-studio`, or your portable OBS root folder).
3. Extract and merge the zip archive into that root directory so the files sit at:
   - `<OBS root>\obs-plugins\64bit\obs-aud-io.dll`
   - `<OBS root>\data\obs-plugins\obs-aud-io\locale\*.ini`
4. Restart OBS Studio.

### Option 2: Install to `%ProgramData%\obs-studio\plugins` (No Program Files changes)

1. Close OBS Studio completely.
2. Open `%ProgramData%\obs-studio\plugins` in File Explorer (create the folder if it does not exist).
3. Create an `obs-aud-io` folder inside it and place the files as:
   - `%ProgramData%\obs-studio\plugins\obs-aud-io\bin\64bit\obs-aud-io.dll`
   - `%ProgramData%\obs-studio\plugins\obs-aud-io\data\locale\*.ini`
4. Restart OBS Studio.

## Usage

- **Receive audio from audcore:** In OBS **Sources**, click `+` and add **aud-io Audio Input**, then select an `aud-io` source.
- **Redirect an individual OBS source:** Right-click any audio source -> **Filters** -> add **aud-io Audio Redirect**, set a stream name, and optionally check **Mute passthrough in OBS (redirect only)**.
- **Send OBS Tracks / Mixes (1–6):** Open **Tools -> aud-io Track Router...**, enable the tracks you want to publish, enter stream names, and click **Apply**.

## Clone & Local Build (Windows x64)

`audcore/aud-io` is linked as a git submodule at `third_party/aud-io`:

```powershell
git clone --recursive https://github.com/reon-nynes/obs-aud-io-plugin.git
cd obs-aud-io-plugin
```

If already cloned without `--recursive`:

```powershell
git submodule update --init --recursive
```

Fetch the OBS Studio SDK and Qt6 dependencies pinned in `buildspec.json` and build:

```powershell
.\ci\setup-obs-deps.ps1
cmake --preset windows-x64 -A x64
cmake --build --preset windows-x64
cmake --install build_x64 --config RelWithDebInfo --prefix "C:/Program Files/obs-studio"
```

## Automated CI & Tag Releases

`.github/workflows/release.yml` checks out submodules recursively (`submodules: recursive`) and runs on `windows-latest` for pushes to `main`, pull requests, manual dispatches, and semantic version tags matching `vX.X.X` (including prerelease tags like `v0.1.0-rc1`).

```powershell
git tag v0.1.0
git push origin v0.1.0
```
