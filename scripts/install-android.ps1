$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$adb = Join-Path $workspace 'tools\android-sdk\platform-tools\adb.exe'
$apk = Join-Path $workspace 'android_app_phat\app\build\outputs\apk\debug\app-debug.apk'
if (-not (Test-Path -LiteralPath $adb)) { throw 'ADB not found. Run setup-android-toolchain.ps1.' }
if (-not (Test-Path -LiteralPath $apk)) { throw 'APK not found. Run build-android.ps1.' }

$online = @(& $adb devices | Where-Object { $_ -match "\tdevice$" })
if ($online.Count -eq 0) {
    throw 'No Android device is authorized. Enable USB debugging, connect the phone, accept the RSA prompt, then retry.'
}

& $adb install -r $apk
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Output 'Installed com.openipc.phonebridge.'
