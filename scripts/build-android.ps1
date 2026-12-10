$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$sdk = Join-Path $workspace 'tools\android-sdk'
$gradle = Join-Path $workspace 'tools\gradle\gradle-8.11.1\bin\gradle.bat'
$jdk = Get-ChildItem 'C:\Program Files\Eclipse Adoptium\jdk-17*' -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $jdk) { throw 'JDK 17 not found. Run scripts\setup-android-toolchain.ps1.' }
$env:JAVA_HOME = $jdk.FullName
$env:ANDROID_SDK_ROOT = $sdk
$env:ANDROID_HOME = $sdk
$asciiProject = Join-Path $workspace 'android_app_phat'
$project = if (Test-Path -LiteralPath $asciiProject) {
    $asciiProject
} else {
    (Get-ChildItem -LiteralPath $workspace -Directory | Where-Object { $_.Name -like 'android_app*' } | Select-Object -First 1).FullName
}
if (-not $project) { throw 'android_app project folder not found.' }
if (-not (Test-Path -LiteralPath $gradle)) { throw 'Gradle 8.11.1 not found. Run scripts\setup-android-toolchain.ps1.' }
Push-Location $project
try {
    & $gradle --no-daemon --stacktrace assembleDebug
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
$apk = Join-Path $project 'app\build\outputs\apk\debug\app-debug.apk'
$versionLine = Get-Content -LiteralPath (Join-Path $project 'app\build.gradle.kts') |
    Select-String 'versionName\s*=\s*"([^"]+)"' | Select-Object -First 1
$version = $versionLine.Matches.Groups[1].Value
if (-not $version) { throw 'Android versionName not found.' }
$distribution = Join-Path $workspace 'dist-mobile'
New-Item -ItemType Directory -Force -Path $distribution | Out-Null
Get-ChildItem -LiteralPath $distribution -File -Filter 'OPB-v*.apk' -ErrorAction SilentlyContinue |
    Remove-Item -Force
$namedApk = Join-Path $distribution "OPB-v$version.apk"
Copy-Item -LiteralPath $apk -Destination $namedApk -Force
Write-Output $namedApk
