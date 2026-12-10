$ErrorActionPreference = 'Stop'

$workspace = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$jdk = Get-ChildItem 'C:\Program Files\Eclipse Adoptium\jdk-17*' -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $jdk) { throw 'JDK 17 is required. Install Eclipse Temurin 17 first.' }
$env:JAVA_HOME = $jdk.FullName
$env:Path = "$($jdk.FullName)\bin;$env:Path"
$tools = Join-Path $workspace 'tools'
$sdkRoot = Join-Path $tools 'android-sdk'
$downloadRoot = Join-Path $tools 'downloads'
$cmdlineUrl = 'https://dl.google.com/android/repository/commandlinetools-win-15859902_latest.zip'
$cmdlineSha256 = '90ae805d20434428bffcb699c290860f19bb5f66a67e6b330067e3de801fb04a'
$gradleUrl = 'https://services.gradle.org/distributions/gradle-8.11.1-bin.zip'

New-Item -ItemType Directory -Force -Path $tools, $downloadRoot | Out-Null

$cmdlineZip = Join-Path $downloadRoot 'commandlinetools-win-latest.zip'
if (-not (Test-Path -LiteralPath $cmdlineZip)) {
    & curl.exe --fail --location --retry 3 --output $cmdlineZip $cmdlineUrl
    if ($LASTEXITCODE -ne 0) { throw "Android command-line tools download failed: $LASTEXITCODE" }
}
$actualHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $cmdlineZip).Hash.ToLowerInvariant()
if ($actualHash -ne $cmdlineSha256) {
    throw "Android command-line tools SHA-256 mismatch: $actualHash"
}

$latestTools = Join-Path $sdkRoot 'cmdline-tools\latest'
if (-not (Test-Path -LiteralPath (Join-Path $latestTools 'bin\sdkmanager.bat'))) {
    $extract = Join-Path $downloadRoot 'android-cli-extract'
    if (Test-Path -LiteralPath $extract) { Remove-Item -LiteralPath $extract -Recurse -Force }
    Expand-Archive -LiteralPath $cmdlineZip -DestinationPath $extract -Force
    New-Item -ItemType Directory -Force -Path (Split-Path $latestTools) | Out-Null
    if (Test-Path -LiteralPath $latestTools) { Remove-Item -LiteralPath $latestTools -Recurse -Force }
    Move-Item -LiteralPath (Join-Path $extract 'cmdline-tools') -Destination $latestTools
}

$env:ANDROID_SDK_ROOT = $sdkRoot
$env:ANDROID_HOME = $sdkRoot
$sdkManager = Join-Path $latestTools 'bin\sdkmanager.bat'
$licenses = [string]::Join("`n", (1..200 | ForEach-Object { 'y' })) + "`n"
$licenses | & $sdkManager --sdk_root=$sdkRoot --licenses | Out-Host
$packages = @(
    'platform-tools',
    'platforms;android-35',
    'build-tools;35.0.0',
    'ndk;27.2.12479018',
    'cmake;3.22.1'
)
& $sdkManager --sdk_root=$sdkRoot @packages | Out-Host

$gradleRoot = Join-Path $tools 'gradle'
$gradleHome = Join-Path $gradleRoot 'gradle-8.11.1'
$gradleZip = Join-Path $downloadRoot 'gradle-8.11.1-bin.zip'
if (-not (Test-Path -LiteralPath $gradleZip)) {
    & curl.exe --fail --location --retry 3 --output $gradleZip $gradleUrl
    if ($LASTEXITCODE -ne 0) { throw "Gradle download failed: $LASTEXITCODE" }
}
if (-not (Test-Path -LiteralPath (Join-Path $gradleHome 'bin\gradle.bat'))) {
    New-Item -ItemType Directory -Force -Path $gradleRoot | Out-Null
    Expand-Archive -LiteralPath $gradleZip -DestinationPath $gradleRoot -Force
}

Write-Output "ANDROID_SDK_ROOT=$sdkRoot"
Write-Output "GRADLE_HOME=$gradleHome"
