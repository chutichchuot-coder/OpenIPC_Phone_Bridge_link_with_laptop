$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$asciiProject = Join-Path $workspace 'desktop_app_nhan'
$project = if (Test-Path -LiteralPath $asciiProject) {
    $asciiProject
} else {
    (Get-ChildItem -LiteralPath $workspace -Directory | Where-Object { $_.Name -like 'Desktop_app*' } | Select-Object -First 1).FullName
}
if (-not $project) { throw 'Desktop project folder not found.' }

$qt = Join-Path $workspace 'tools\Qt\6.8.3\mingw_64'
$mingw = Join-Path $workspace 'tools\Qt\Tools\mingw1310_64'
$ffmpeg = if ($env:FFMPEG_ROOT) { $env:FFMPEG_ROOT } else { Join-Path $workspace 'tools\ffmpeg' }
if (-not (Test-Path -LiteralPath (Join-Path $qt 'lib\cmake\Qt6\Qt6Config.cmake'))) {
    throw 'Qt 6.8.3 MinGW not found. Run the Qt setup step first.'
}
if (-not (Test-Path -LiteralPath (Join-Path $ffmpeg 'include\libavcodec\avcodec.h'))) {
    throw 'FFmpeg development files not found. Set FFMPEG_ROOT or install tools\ffmpeg.'
}
if (-not (Test-Path -LiteralPath (Join-Path $mingw 'bin\g++.exe'))) {
    throw 'Qt-compatible MinGW 13.1 not found. Install tools_mingw1310 first.'
}

$env:PATH = "$($mingw)\bin;$($qt)\bin;C:\msys64\ucrt64\bin;$env:PATH"
$cmake = (Get-Command cmake.exe -ErrorAction Stop).Source
$build = Join-Path $project 'build'
New-Item -ItemType Directory -Force -Path $build | Out-Null

& $cmake -S $project -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_PREFIX_PATH=$qt" "-DFFMPEG_ROOT=$ffmpeg" `
    "-DCMAKE_CXX_COMPILER=$mingw/bin/g++.exe"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake --build $build --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Output (Join-Path $build 'OpenIPCPhoneBridge.exe')
