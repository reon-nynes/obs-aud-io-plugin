param(
    [string]$BuildSpecPath = "buildspec.json",
    [string]$DepsDir = ".deps"
)

$ErrorActionPreference = "Stop"
$PSNativeCommandUseErrorActionPreference = $true
$ProgressPreference = "SilentlyContinue"

$spec = Get-Content -Raw -Path $BuildSpecPath | ConvertFrom-Json
$obsVersion = $spec.dependencies.'obs-studio'.version
$obsBaseUrl = $spec.dependencies.'obs-studio'.baseUrl
$prebuiltVersion = $spec.dependencies.prebuilt.version
$prebuiltBaseUrl = $spec.dependencies.prebuilt.baseUrl
$qt6Version = $spec.dependencies.qt6.version
$qt6BaseUrl = $spec.dependencies.qt6.baseUrl

$depsRoot = Resolve-Path (New-Item -ItemType Directory -Force -Path $DepsDir)
$obsDepsDir = Join-Path $depsRoot "obs-deps"
$qt6Dir = Join-Path $depsRoot "obs-deps-qt6"
$obsSdkDir = Join-Path $depsRoot "obs-sdk"
$obsSrcParent = Join-Path $depsRoot "obs-src"
$obsBuildDir = Join-Path $depsRoot "obs-build"
$markerFile = Join-Path $obsSdkDir ".sdk-ready-$obsVersion-$prebuiltVersion-$qt6Version"

if (Test-Path $markerFile) {
    Write-Host "[setup-obs-deps] Cached OBS SDK found at $obsSdkDir"
    exit 0
}

function Download-And-Extract {
    param([string]$Url, [string]$ZipPath, [string]$DestDir)
    if (-not (Test-Path $ZipPath)) {
        Write-Host "[setup-obs-deps] Downloading $Url"
        Invoke-WebRequest -Uri $Url -OutFile $ZipPath -UseBasicParsing
    }
    if (Test-Path $DestDir) {
        Remove-Item -Recurse -Force $DestDir
    }
    New-Item -ItemType Directory -Force -Path $DestDir | Out-Null
    Write-Host "[setup-obs-deps] Extracting $ZipPath -> $DestDir"
    Expand-Archive -Path $ZipPath -DestinationPath $DestDir -Force
}

$prebuiltZip = Join-Path $depsRoot "windows-deps-$prebuiltVersion-x64.zip"
$qt6Zip = Join-Path $depsRoot "windows-deps-qt6-$qt6Version-x64.zip"
$obsZip = Join-Path $depsRoot "obs-studio-$obsVersion.zip"

Download-And-Extract "$prebuiltBaseUrl/$prebuiltVersion/windows-deps-$prebuiltVersion-x64.zip" $prebuiltZip $obsDepsDir
Download-And-Extract "$qt6BaseUrl/$qt6Version/windows-deps-qt6-$qt6Version-x64.zip" $qt6Zip $qt6Dir
Download-And-Extract "$obsBaseUrl/$obsVersion.zip" $obsZip $obsSrcParent

$obsSrcDir = Join-Path $obsSrcParent "obs-studio-$obsVersion"
if (-not (Test-Path $obsSrcDir)) {
    throw "Expected OBS Studio source directory not found: $obsSrcDir"
}

Write-Host "[setup-obs-deps] Configuring minimal OBS SDK (libobs + obs-frontend-api)..."
cmake -S $obsSrcDir -B $obsBuildDir -A x64 `
    -DCMAKE_PREFIX_PATH="$obsDepsDir;$qt6Dir" `
    -DCMAKE_INSTALL_PREFIX="$obsSdkDir" `
    -DCMAKE_COMPILE_WARNING_AS_ERROR=OFF `
    -DENABLE_PLUGINS=OFF `
    -DENABLE_SCRIPTING=OFF `
    -DENABLE_BROWSER=OFF `
    -DENABLE_VST=OFF `
    -DENABLE_AJA=OFF `
    -DENABLE_WEBRTC=OFF `
    -DENABLE_VLC=OFF `
    -DENABLE_NEW_MPEGTS_OUTPUT=OFF `
    -DENABLE_LIBFDK=OFF `
    -DENABLE_NVENC=OFF `
    -DENABLE_QSV11=OFF `
    -DENABLE_RTMPS=OFF `
    -DENABLE_SERVICE_UPDATES=OFF `
    -DENABLE_UPDATER=OFF `
    -DBUILD_TESTS=OFF

Write-Host "[setup-obs-deps] Building libobs and obs-frontend-api..."
cmake --build $obsBuildDir --config RelWithDebInfo --target libobs obs-frontend-api --parallel -- /p:TreatWarningAsError=false

Write-Host "[setup-obs-deps] Installing OBS SDK (Runtime + Development components) to $obsSdkDir..."
$installScripts = @(
    (Join-Path $obsBuildDir "deps\w32-pthreads\cmake_install.cmake"),
    (Join-Path $obsBuildDir "libobs\cmake_install.cmake"),
    (Join-Path $obsBuildDir "frontend\api\cmake_install.cmake"),
    (Join-Path $obsBuildDir "UI\obs-frontend-api\cmake_install.cmake")
)
foreach ($script in $installScripts) {
    if (Test-Path $script) {
        # Default component installs runtime DLLs; Development component (EXCLUDE_FROM_ALL on Windows)
        # installs headers, .lib import libraries, and libobsConfig.cmake / obs-frontend-apiConfig.cmake.
        cmake -DCMAKE_INSTALL_CONFIG_NAME=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$obsSdkDir" -P $script
        cmake -DCMAKE_INSTALL_CONFIG_NAME=RelWithDebInfo -DCMAKE_INSTALL_COMPONENT=Development -DCMAKE_INSTALL_PREFIX="$obsSdkDir" -P $script
    }
}

$libobsCfg = Get-ChildItem -Path $obsSdkDir -Recurse -Filter "libobs*Config.cmake" -ErrorAction SilentlyContinue
$frontendCfg = Get-ChildItem -Path $obsSdkDir -Recurse -Filter "obs-frontend-api*Config.cmake" -ErrorAction SilentlyContinue
if (-not $libobsCfg) {
    throw "libobsConfig.cmake was not installed under $obsSdkDir"
}
Write-Host "[setup-obs-deps] Verified CMake configs:"
$libobsCfg | ForEach-Object { Write-Host "  $($_.FullName)" }
$frontendCfg | ForEach-Object { Write-Host "  $($_.FullName)" }

# Clean up heavy source/build scratch directories to keep CI cache compact
Remove-Item -Recurse -Force $obsSrcParent, $obsBuildDir, $prebuiltZip, $qt6Zip, $obsZip -ErrorAction SilentlyContinue

New-Item -ItemType Directory -Force -Path $obsSdkDir | Out-Null
Set-Content -Path $markerFile -Value "ok"
Write-Host "[setup-obs-deps] OBS SDK ready at $obsSdkDir"
