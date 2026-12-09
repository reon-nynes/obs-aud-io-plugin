# obs-aud-io

Windows OBS Studio plugin integrating **audcore/aud-io (`v0.2.0`)** lock-free shared-memory audio I/O:

1. **aud-io Audio Input Source** (`OBS_SOURCE_TYPE_INPUT`): Receives any `aud-io` stream into OBS with alias-aware discovery, live source switching, and optional native-format mode (letting OBS handle resampling) or fixed `F32` mode.
2. **aud-io Audio Redirect Filter** (`OBS_SOURCE_TYPE_FILTER`): Attaches to any OBS audio source to send its post-filter audio to `aud-io`, with an optional **Mute passthrough (redirect only)** toggle.
3. **aud-io Track / Mix Router (Tracks 1–6)** (`obs_add_raw_audio_callback`): Sends any OBS mixer track (`1–6`) to `aud-io` continuously (even when not streaming or recording), configurable via **Tools -> aud-io Track Router...** and persisted to `tracks.json`.

## Clone & Submodule Setup

`audcore/aud-io` is linked as a git submodule at `third_party/aud-io`:

```powershell
git clone --recursive https://github.com/reon-nynes/obs-aud-io-plugin.git
```

If already cloned without `--recursive`:

```powershell
git submodule update --init --recursive
```

## Local Build (Windows x64)

Dependencies (`obs-studio`, `obs-deps`, and `Qt6`) are pinned in `buildspec.json` and fetched into `.deps/` by `ci/setup-obs-deps.ps1`:

```powershell
.\ci\setup-obs-deps.ps1
cmake --preset windows-x64
cmake --build --preset windows-x64
cmake --install build_x64 --config RelWithDebInfo --prefix "C:/Program Files/obs-studio"
```

## Automated CI & Tag Releases

`.github/workflows/release.yml` checks out submodules recursively (`submodules: recursive`) and runs on `windows-latest` for pushes to `main`, pull requests, manual dispatches, and semantic version tags matching `vX.X.X` (including prerelease tags like `v0.1.0-rc1`).

To cut a release:

```powershell
git tag v0.1.0
git push origin v0.1.0
```
