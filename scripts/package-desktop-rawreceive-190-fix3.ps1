$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$aiProject = Join-Path $workspace 'Desktop_app_ai_109_rawreceive'
$qt = Join-Path $workspace 'tools\Qt\6.8.3\mingw_64'
$mingw = Join-Path $workspace 'tools\Qt\Tools\mingw1310_64'
$ffmpeg = if ($env:FFMPEG_ROOT) { $env:FFMPEG_ROOT } else { Join-Path $workspace 'tools\ffmpeg' }
$opencvInstall = Join-Path $workspace 'tools\opencv-mingw'
$opencvCmake = Join-Path $opencvInstall 'x64\mingw\lib'
$opencvBin = Join-Path $opencvInstall 'x64\mingw\bin'
$opencvBuild = Join-Path $workspace 'tools\opencv-build-mingw'
$opencvSource = Join-Path $workspace 'tools\opencv-src\opencv-4.10.0'
$opencvZip = Join-Path $workspace 'tools\downloads\opencv-4.10.0.zip'
$build = Join-Path $aiProject 'build-rawreceive-190'
$stage = Join-Path $workspace 'tools\opb-rawreceive-190-package'
$modelStage = Join-Path $workspace 'tools\ai-model-stage-rawreceive-190'
$outputDir = Join-Path $workspace 'dist-laptop-raw'
$outputFile = Join-Path $outputDir 'OPB-win-1.9.0AIO-rawreceive-fix3.exe'

function Require-Path([string]$path, [string]$message) {
    if (-not (Test-Path -LiteralPath $path)) { throw $message }
}

Require-Path $aiProject 'AI project is missing.'
Require-Path (Join-Path $qt 'lib\cmake\Qt6\Qt6Config.cmake') 'Qt 6.8.3 MinGW not found.'
Require-Path (Join-Path $mingw 'bin\g++.exe') 'Qt-compatible MinGW 13.1 not found.'
Require-Path (Join-Path $ffmpeg 'include\libavcodec\avcodec.h') 'FFmpeg development files not found.'

$env:FFMPEG_ROOT = $ffmpeg
$env:PATH = "$($mingw)\bin;$($qt)\bin;$($opencvBin);$($ffmpeg)\bin;C:\msys64\ucrt64\bin;$env:PATH"
$cmake = (Get-Command cmake.exe -ErrorAction Stop).Source

$opencvCache = Join-Path $opencvBuild 'CMakeCache.txt'
$opencvReady = (Test-Path -LiteralPath (Join-Path $opencvCmake 'OpenCVConfig.cmake')) -and
    (Test-Path -LiteralPath $opencvCache) -and
    [bool](Select-String -LiteralPath $opencvCache -Pattern '^WITH_OPENCL:BOOL=ON$' -Quiet) -and
    [bool](Select-String -LiteralPath $opencvCache -Pattern '^OPENCV_DNN_OPENCL:BOOL=ON$' -Quiet)
if (-not $opencvReady) {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $opencvZip) | Out-Null
    if (-not (Test-Path -LiteralPath $opencvZip)) {
        Invoke-WebRequest -Uri 'https://github.com/opencv/opencv/archive/refs/tags/4.10.0.zip' -OutFile $opencvZip -UseBasicParsing
    }
    if (-not (Test-Path -LiteralPath (Join-Path $opencvSource 'CMakeLists.txt'))) {
        $sourceRoot = Split-Path -Parent $opencvSource
        New-Item -ItemType Directory -Force -Path $sourceRoot | Out-Null
        Expand-Archive -LiteralPath $opencvZip -DestinationPath $sourceRoot -Force
    }
    $opencvConfigure = @(
        '-S', $opencvSource, '-B', $opencvBuild, '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', "-DCMAKE_INSTALL_PREFIX=$opencvInstall",
        ("-DCMAKE_CXX_COMPILER={0}/bin/g++.exe" -f $mingw),
        '-DBUILD_LIST=core,imgproc,dnn', '-DBUILD_TESTS=OFF',
        '-DBUILD_PERF_TESTS=OFF', '-DBUILD_EXAMPLES=OFF',
        '-DBUILD_opencv_apps=OFF', '-DBUILD_opencv_python3=OFF',
        '-DWITH_FFMPEG=OFF', '-DWITH_GSTREAMER=OFF', '-DWITH_QT=OFF',
        '-DWITH_OPENGL=OFF', '-DWITH_IPP=OFF', '-DWITH_TBB=OFF',
        '-DWITH_OPENCL=ON', '-DOPENCV_DNN_OPENCL=ON', '-DWITH_PROTOBUF=ON'
    )
    & $cmake @opencvConfigure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cmake '--build' $opencvBuild '--parallel' '4'
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    & $cmake '--install' $opencvBuild
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
Require-Path (Join-Path $opencvCmake 'OpenCVConfig.cmake') 'OpenCV native build is incomplete.'

$prototypeProject = (Get-ChildItem -LiteralPath $workspace -Directory |
    Where-Object { $_.Name -like 'camera yolo*' } |
    Select-Object -First 1).FullName
Require-Path $prototypeProject 'YOLO prototype folder is missing.'
$modelSource = Join-Path $prototypeProject 'yolo11n.pt'
Require-Path $modelSource 'Prototype yolo11n.pt is missing.'
$python = Join-Path $prototypeProject '.venv\Scripts\python.exe'
Require-Path $python 'Prototype Python 3.11 environment is missing.'
New-Item -ItemType Directory -Force -Path $modelStage | Out-Null
$modelCopy = Join-Path $modelStage 'yolo11n.pt'
$onnxModel = Join-Path $modelStage 'yolo11n-320.onnx'
$exportedModel = Join-Path $modelStage 'yolo11n.onnx'
$sampleImage = Join-Path $modelStage 'bus.jpg'
Copy-Item -LiteralPath $modelSource -Destination $modelCopy -Force
Copy-Item -LiteralPath (Join-Path $prototypeProject '.venv\Lib\site-packages\ultralytics\assets\bus.jpg') -Destination $sampleImage -Force
if (-not (Test-Path -LiteralPath $onnxModel)) {
    if (Test-Path -LiteralPath $exportedModel) {
        Remove-Item -LiteralPath $exportedModel -Force
    }
    $exportCode = @"
from ultralytics import YOLO
model = YOLO(r'$modelCopy')
model.export(format='onnx', imgsz=320, batch=1, dynamic=False, simplify=False, nms=False, device='cpu', opset=12)
"@
    & $python '-c' $exportCode
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    Require-Path $exportedModel 'YOLO11n ONNX export did not produce the expected file.'
    Move-Item -LiteralPath $exportedModel -Destination $onnxModel -Force
}
Require-Path $onnxModel 'YOLO11n ONNX export failed.'

$iconSource = Join-Path $workspace 'hihihihi.jpg_77001275.ico'
Require-Path $iconSource 'Shortcut icon hihihihi.jpg_77001275.ico is missing.'

New-Item -ItemType Directory -Force -Path $build | Out-Null
$configure = @(
    '-S', $aiProject, '-B', $build, '-G', 'Ninja',
    '-DCMAKE_BUILD_TYPE=Release', '-DBUILD_TESTING=ON',
    "-DCMAKE_PREFIX_PATH=$qt", "-DFFMPEG_ROOT=$ffmpeg",
    "-DOpenCV_DIR=$opencvCmake",
    ("-DCMAKE_CXX_COMPILER={0}/bin/g++.exe" -f $mingw)
)
& $cmake @configure
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $cmake '--build' $build '--parallel'
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
$env:PATH = "$($mingw)\bin;$($qt)\bin;$($opencvBin);$($ffmpeg)\bin;C:\msys64\ucrt64\bin;$env:PATH"
$env:QT_PLUGIN_PATH = Join-Path $qt 'plugins'
$ctest = (Get-Command ctest.exe -ErrorAction Stop).Source
& $ctest '--test-dir' $build '--output-on-failure'
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $build 'OpenIPCPhoneBridgeRawReceiveTests.exe') $onnxModel $sampleImage
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (Test-Path -LiteralPath $stage) {
    Get-ChildItem -LiteralPath $stage -Force | Remove-Item -Recurse -Force
} else {
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
}
$exe = Join-Path $build 'OpenIPCPhoneBridgeRawReceive.exe'
Require-Path $exe 'AI desktop executable was not built.'
Copy-Item -LiteralPath $exe -Destination (Join-Path $stage 'OpenIPCPhoneBridge.exe') -Force
$windeployqt = Join-Path $qt 'bin\windeployqt.exe'
$previousErrorAction = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
& $windeployqt '--release' '--no-translations' '--qmldir' (Join-Path $aiProject 'qml') (Join-Path $stage 'OpenIPCPhoneBridge.exe') 2>&1 | Out-File (Join-Path $workspace 'tools\windeployqt-rawreceive.log')
$deployExitCode = $LASTEXITCODE
$ErrorActionPreference = $previousErrorAction
if ($deployExitCode -ne 0) { exit $deployExitCode }
Copy-Item -Path (Join-Path $ffmpeg 'bin\*.dll') -Destination $stage -Force
Copy-Item -Path (Join-Path $opencvBin '*.dll') -Destination $stage -Force
foreach ($runtimeDll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    Copy-Item -LiteralPath (Join-Path $mingw "bin\$runtimeDll") -Destination $stage -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $stage 'models') | Out-Null
Copy-Item -LiteralPath $onnxModel -Destination (Join-Path $stage 'models\yolo11n.onnx') -Force
Copy-Item -LiteralPath $iconSource -Destination (Join-Path $stage 'hihihihi.jpg_77001275.ico') -Force

$sevenZipRoot = Join-Path $workspace 'tools\7zip'
$sevenZip = Join-Path $sevenZipRoot '7z.exe'
$sfx = Join-Path $sevenZipRoot '7zCon.sfx'
if (-not (Test-Path -LiteralPath $sevenZip) -or -not (Test-Path -LiteralPath $sfx)) {
    $installer = Join-Path $workspace 'tools\downloads\7z2409-x64.exe'
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $installer) | Out-Null
    if (-not (Test-Path -LiteralPath $installer)) {
        Invoke-WebRequest -Uri 'https://www.7-zip.org/a/7z2409-x64.exe' -OutFile $installer -UseBasicParsing
    }
    New-Item -ItemType Directory -Force -Path $sevenZipRoot | Out-Null
    & $installer '/S' "/D=$sevenZipRoot"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
Require-Path $sevenZip '7-Zip command line tool is missing.'
Require-Path $sfx '7-Zip console SFX module is missing.'

$launcherSource = Join-Path $aiProject 'src\launcher.cpp'
$launcher = Join-Path $build 'OPBLauncher.exe'
$gxx = Join-Path $mingw 'bin\g++.exe'
& $gxx '-std=c++20' '-O2' '-static' '-static-libgcc' '-static-libstdc++' '-mwindows' '-municode' $launcherSource '-lole32' '-lshell32' '-luuid' '-o' $launcher
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Require-Path $launcher 'AI launcher was not built.'

$payload = Join-Path $workspace 'tools\opb-rawreceive-190-payload.7z'
if (Test-Path -LiteralPath $payload) { Remove-Item -LiteralPath $payload -Force }
& $sevenZip 'a' '-t7z' '-mx=5' $payload (Join-Path $stage '*')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$launcherSize = [UInt64](Get-Item -LiteralPath $launcher).Length
$sfxSize = [UInt64](Get-Item -LiteralPath $sfx).Length
$payloadSize = [UInt64](Get-Item -LiteralPath $payload).Length
$footer = New-Object byte[] 32
[Array]::Copy([Text.Encoding]::ASCII.GetBytes('OPBRW001'), 0, $footer, 0, 8)
[Array]::Copy([BitConverter]::GetBytes($launcherSize), 0, $footer, 8, 8)
[Array]::Copy([BitConverter]::GetBytes($sfxSize), 0, $footer, 16, 8)
[Array]::Copy([BitConverter]::GetBytes($payloadSize), 0, $footer, 24, 8)

New-Item -ItemType Directory -Force -Path $outputDir | Out-Null
if (Test-Path -LiteralPath $outputFile) {
    Remove-Item -LiteralPath $outputFile -Force
}
$outputStream = [IO.File]::Open($outputFile, [IO.FileMode]::Create, [IO.FileAccess]::Write, [IO.FileShare]::None)
try {
    foreach ($part in @($launcher, $sfx, $payload)) {
        $inputStream = [IO.File]::OpenRead($part)
        try { $inputStream.CopyTo($outputStream) } finally { $inputStream.Dispose() }
    }
    $outputStream.Write($footer, 0, $footer.Length)
} finally {
    $outputStream.Dispose()
}

Write-Output $outputFile
