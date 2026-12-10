$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$project = Join-Path $workspace 'desktop_app_nhan'
$qt = Join-Path $workspace 'tools\Qt\6.8.3\mingw_64'
$mingw = Join-Path $workspace 'tools\Qt\Tools\mingw1310_64'
$ffmpeg = if ($env:FFMPEG_ROOT) { $env:FFMPEG_ROOT } else { Join-Path $workspace 'tools\ffmpeg' }
$env:FFMPEG_ROOT = $ffmpeg
$env:PATH = "$($mingw)\bin;$($qt)\bin;C:\msys64\ucrt64\bin;$env:PATH"

& (Join-Path $PSScriptRoot 'build-desktop.ps1')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $project 'build\OpenIPCPhoneBridge.exe'
$package = Join-Path $project 'build\package'
New-Item -ItemType Directory -Force -Path $package | Out-Null
Get-ChildItem -LiteralPath $package -Force | Remove-Item -Recurse -Force
Copy-Item -LiteralPath $exe -Destination $package -Force

$windeployqt = Join-Path $qt 'bin\windeployqt.exe'
& $windeployqt --release --no-translations --qmldir (Join-Path $project 'qml') (Join-Path $package 'OpenIPCPhoneBridge.exe')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Copy-Item -Path (Join-Path $ffmpeg 'bin\*.dll') -Destination $package -Force

Write-Output $package
