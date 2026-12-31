<#
.SYNOPSIS
    Builds everything in Release and collects the files of a GitHub release in dist\v<version>\.
.DESCRIPTION
    The version comes from project(... VERSION x.y.z) in CMakeLists.txt; the release's tag is v<version>, which
    Mbox Hub compares with its own version. The files:
      mbox2hub.exe, mbox2asio.dll, mbox2-open.bin   single files, which Mbox Hub's updater and the Raspberry Pi
                                                    installer (pi/flash.sh) download by these names
      Mbox2MiniSetup-Windows.exe                    the graphical installer with all three inside
    The Linux package, Mbox2MiniSetup-Linux-x86_64.tar.gz, comes from tools/release/package-linux.sh; put it in
    dist\ and this script adds it.
    With -Publish, also creates the release on GitHub (gh CLI) from those files and -NotesFile.
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\release\package.ps1
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tools\release\package.ps1 -Publish -NotesFile notes.md
#>
param(
    [switch]$Publish,
    [string]$NotesFile
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path

$cmakeLists = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeLists -notmatch 'project\(mbox2 VERSION (\d+\.\d+\.\d+)') { throw 'No project(mbox2 VERSION x.y.z) in CMakeLists.txt.' }
$version = $Matches[1]
$tag = "v$version"
$repository = 'ItsMeATaco/mbox2-mini-open-firmware'
if ($cmakeLists -match 'set\(MBOX2_REPOSITORY "([^"]+)"') { $repository = $Matches[1] }
if ($Publish -and -not (Test-Path $NotesFile)) { throw 'Publishing needs -NotesFile with the release text.' }

Write-Host "Building $tag ..."
$build = Join-Path $root 'build\release'   # its own tree: the everyday build's hub may be running (--fresh: also after the project moved)
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'tools\firmware\build.ps1') | Out-Host
if ($LASTEXITCODE -ne 0) { throw 'Firmware build failed.' }
$firmware = Join-Path $root 'build\firmware\mbox2-open.bin'
& cmake --fresh -S $root -B $build -G 'Visual Studio 17 2022' -A x64 "-DMBOX2_REPOSITORY=$repository" "-DMBOX2_FIRMWARE=$firmware" | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
& cmake --build $build --config Release --target mbox2-setup mbox2-installer_dfu_test mbox2-installer_flash_test -- -m | Out-Host
if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
foreach ($test in 'dfu_test', 'flash_test') {
    & (Join-Path $build "src\installer\Release\mbox2-installer_$test.exe") | Select-Object -Last 1
    if ($LASTEXITCODE -ne 0) { throw "$test failed." }
}

$dist = Join-Path $root "dist\$tag"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Force $dist | Out-Null
$files = @{
    'mbox2hub.exe'               = Join-Path $build 'src\hub\Release\mbox2hub.exe'
    'mbox2asio.dll'              = Join-Path $build 'src\asio\Release\mbox2asio.dll'
    'mbox2-open.bin'             = $firmware
    'Mbox2MiniSetup-Windows.exe' = Join-Path $build 'src\installer\Release\Mbox2MiniSetup.exe'
    'remove-avid-leftovers.ps1'  = Join-Path $root 'tools\setup\remove-avid-leftovers.ps1'
}
foreach ($name in $files.Keys) { Copy-Item $files[$name] (Join-Path $dist $name) }
$linux = Join-Path $root 'dist\Mbox2MiniSetup-Linux-x86_64.tar.gz'
if (Test-Path $linux) { Copy-Item $linux $dist } elseif ($Publish) { throw 'No Linux package: run tools/release/package-linux.sh first.' }

$assets = Get-ChildItem $dist -File
$assets | ForEach-Object { '{0,-36} {1,10:N0} bytes  SHA-256 {2}' -f $_.Name, $_.Length, (Get-FileHash $_.FullName).Hash.ToLower() }
Write-Host "Release files in $dist" -ForegroundColor Green

if ($Publish) {
    & gh release create $tag @($assets.FullName) --repo $repository --title "Mbox 2 Mini open firmware $tag" --notes-file $NotesFile
    if ($LASTEXITCODE -ne 0) { throw 'gh release create failed.' }
}
