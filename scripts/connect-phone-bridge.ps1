param(
    [Parameter(Mandatory = $true)] [string]$LaptopIp,
    [int]$Port = 47002
)

Write-Output "Laptop IP for Android: $LaptopIp"
Write-Output "Android app destination: $LaptopIp:$Port"
Write-Output "On the desktop app, press Start receiver with UDP port $Port."
