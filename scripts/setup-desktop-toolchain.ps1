$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$tools = Join-Path $workspace 'tools'
$downloads = Join-Path $tools 'downloads'
$qtRoot = Join-Path $tools 'Qt'
$qt = Join-Path $qtRoot '6.8.3\mingw_64'
$mingw = Join-Path $qtRoot 'Tools\mingw1310_64'
$ffmpeg = Join-Path $tools 'ffmpeg'
$ffmpegZip = Join-Path $downloads 'ffmpeg-master-latest-win64-gpl-shared.zip'
$ffmpegUrl = 'https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-gpl-shared.zip'

New-Item -ItemType Directory -Force -Path $tools, $downloads | Out-Null
$python = (Get-Command python.exe -ErrorAction SilentlyContinue).Source
if (-not $python) { throw 'Python 3 is required for aqtinstall.' }

& $python -m aqt --help *> $null
if ($LASTEXITCODE -ne 0) {
    & $python -m pip install --user aqtinstall
    if ($LASTEXITCODE -ne 0) { throw 'Could not install aqtinstall.' }
}

if (-not (Test-Path -LiteralPath (Join-Path $qt 'lib\cmake\Qt6\Qt6Config.cmake'))) {
    & $python -m aqt install-qt windows desktop 6.8.3 win64_mingw --outputdir $qtRoot
    if ($LASTEXITCODE -ne 0) { throw 'Qt installation failed.' }
}

if (-not (Test-Path -LiteralPath (Join-Path $mingw 'bin\g++.exe'))) {
    & $python -m aqt install-tool windows desktop tools_mingw1310 --outputdir $qtRoot
    if ($LASTEXITCODE -ne 0) { throw 'Qt-compatible MinGW installation failed.' }
}

if (-not (Test-Path -LiteralPath (Join-Path $ffmpeg 'include\libavcodec\avcodec.h'))) {
    if (-not (Test-Path -LiteralPath $ffmpegZip)) {
        & curl.exe --fail --location --retry 3 --output $ffmpegZip $ffmpegUrl
        if ($LASTEXITCODE -ne 0) { throw 'FFmpeg download failed.' }
    }
    $extract = Join-Path $downloads 'ffmpeg-desktop-extract'
    if (Test-Path -LiteralPath $extract) { Remove-Item -LiteralPath $extract -Recurse -Force }
    Expand-Archive -LiteralPath $ffmpegZip -DestinationPath $extract -Force
    $source = Get-ChildItem -LiteralPath $extract -Directory | Select-Object -First 1
    if (-not $source) { throw 'FFmpeg archive layout is unexpected.' }
    New-Item -ItemType Directory -Force -Path $ffmpeg | Out-Null
    Copy-Item -Path (Join-Path $source.FullName '*') -Destination $ffmpeg -Recurse -Force
}

if (-not (Test-Path -LiteralPath (Join-Path $ffmpeg 'include\libavcodec\avcodec.h'))) {
    throw 'FFmpeg development headers are missing after setup.'
}

Write-Output "QT_ROOT=$qtRoot"
Write-Output "FFMPEG_ROOT=$ffmpeg"
