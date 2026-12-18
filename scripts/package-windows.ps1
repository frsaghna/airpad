$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
$DistDir = Join-Path $ScriptDir "dist"
$StageDir = Join-Path $DistDir "airpad-windows-x86_64"
$DesktopDir = Join-Path $ScriptDir "apps\desktop"
$ReleaseDir = Join-Path $DesktopDir "build\windows\x64\runner\Release"

Write-Host "=== Packaging AIRPAD for Windows (x86_64) ==="

if (Test-Path $StageDir) {
    Remove-Item -Recurse -Force $StageDir
}
New-Item -ItemType Directory -Path $StageDir -Force | Out-Null

Write-Host "--- Compiling AIRPAD desktop receiver (Flutter release) ---"
Push-Location $DesktopDir
try {
    flutter pub get
    flutter build windows --release
} finally {
    Pop-Location
}

Copy-Item -Recurse -Path (Join-Path $ReleaseDir "*") -Destination $StageDir

$ZipPath = Join-Path $DistDir "airpad-windows-x86_64.zip"
if (Test-Path $ZipPath) {
    Remove-Item -Force $ZipPath
}
Compress-Archive -Path $StageDir -DestinationPath $ZipPath -Force

Write-Host "=== Build and packaging complete: $ZipPath ==="
