<#
    Name:        make_release.ps1
    Description: packages the player's Windows release archive: release\GunBall-<version>-win64.zip,
                 for a GitHub Release, with strict allow-list and zero-ROM-data verification
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Makaimura Recomp's tools/make_release.ps1 (BSD-3-Clause).

    Run from the repository root after a Release build:
        cmake --build build/msvc --config Release
        powershell -ExecutionPolicy Bypass -File tools\make_release.ps1
#>
param(
    [string]$Version = "",
    [switch]$Linux
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

# Read version from CMakeLists.txt so package and window title always match
$cmake = Get-Content "CMakeLists.txt" -Raw
if ($cmake -notmatch 'project\(gunball\s+VERSION\s+(\d+\.\d+\.\d+)') {
    throw "No 'project(gunball VERSION x.y.z' in CMakeLists.txt"
}
$built = $Matches[1]
if ($Version -eq "") { $Version = $built }
elseif ($Version -ne $built) {
    throw "-Version $Version does not match CMakeLists.txt ($built): update CMakeLists.txt and rebuild"
}

$name = "GunBall-$Version-win64"
$out = Join-Path $root "release\$name"
$zip = Join-Path $root "release\$name.zip"

# Strict allow-list: only these files may enter the release package
$sdlLicense = Get-ChildItem "build\downloads\sdl2\SDL2-*\*" -File -ErrorAction SilentlyContinue |
    Where-Object { $_.Name -in "COPYING.txt", "LICENSE.txt" } | Select-Object -First 1
if (-not $sdlLicense) {
    throw "No SDL2 LICENSE.txt or COPYING.txt in build\downloads\sdl2 (unpack SDL2-devel-2.x.x-VC there)"
}
$built_exe = "build\bin\gunball.exe"
$files = [ordered]@{
    $built_exe                         = "gunball.exe"
    "build\bin\SDL2.dll"               = "SDL2.dll"
    "ports\sdl2\release\README.txt"    = "README.txt"
    "CHANGELOG.md"                     = "CHANGES.txt"
    "LICENSE"                          = "licenses\LICENSE.txt"
    "ports\sdl2\release\NOTICES.txt"   = "licenses\NOTICES.txt"
}
$files[$sdlLicense.FullName.Substring($root.Length + 1)] = "licenses\SDL2.txt"

foreach ($from in $files.Keys) {
    if (-not (Test-Path $from -PathType Leaf)) {
        throw "Missing: $from (build Release first?)"
    }
}

# Verify CHANGELOG.md has a section for this version
$changes = Get-Content "CHANGELOG.md" -Raw
if ($changes -notmatch "(?m)^## v$([regex]::Escape($Version))\b") {
    throw "CHANGELOG.md has no '## v$Version' section"
}

# ---- Linux package via Docker (tools/linux) ----
if ($Linux) {
    docker build -t gunball-linux tools/linux
    if ($LASTEXITCODE -ne 0) { throw "Failed to build Docker image gunball-linux (is Docker Desktop running?)" }
    docker run --rm -v "${root}:/work" gunball-linux sh -c "sed 's/\r$//' /work/tools/linux/make_release.sh | sh -s -- $Version"
    exit $LASTEXITCODE
}

# Ensure gunball.exe is newer than all C/H sources
$exe = Get-Item $built_exe
$newest = Get-ChildItem "ports\sdl2", "runtime", "src" -Recurse -Include *.c, *.h |
    Sort-Object LastWriteTime | Select-Object -Last 1
if ($newest -and $newest.LastWriteTime -gt $exe.LastWriteTime) {
    throw "$built_exe is older than $($newest.FullName): rebuild Release first"
}

# Stage fresh output directory
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
if (Test-Path $zip) { Remove-Item $zip -Force }
New-Item -ItemType Directory -Path (Join-Path $out "licenses") -Force | Out-Null
foreach ($from in $files.Keys) {
    Copy-Item $from (Join-Path $out $files[$from])
}

# Normalize text files to CRLF for Windows Notepad
foreach ($text in "README.txt", "CHANGES.txt", "licenses\LICENSE.txt", "licenses\NOTICES.txt") {
    $path = Join-Path $out $text
    $content = (Get-Content $path -Raw).Replace("`r`n", "`n").Replace("`n", "`r`n")
    Set-Content $path $content -NoNewline -Encoding ASCII
}

# ---- Verification checks ----
$problems = @()
$allowed = @($files.Values)
foreach ($file in Get-ChildItem $out -Recurse -File) {
    $relative = $file.FullName.Substring($out.Length + 1)
    if ($allowed -notcontains $relative) { $problems += "not on allow-list: $relative" }
    if ($file.Extension -in ".zip", ".7z", ".dat", ".part", ".hi", ".state", ".inp", ".ini", ".bin", ".rom", ".regions", ".avi", ".mp4") {
        $problems += "banned ROM/data/save/settings extension: $relative"
    }
}

# Check for known Gun Ball / Nitro Ball MAME ROM filenames
$romNames = @(
    "gl00.14b", "gl01.16b", "gl02.18b", "gl03.14d", "gl04.16d", "gl05.18d",
    "jk00.16f", "jk01.16h", "jk02.15f", "jk03.15h", "jk04.6a", "jk05.7a",
    "jk06.9a", "jk07.11a", "jk08.15e", "jk09.16e", "jk10.1a", "jk11.2a",
    "jk12.16l", "jn-00.17l", "gunball.regions"
)
foreach ($romName in $romNames) {
    if (Get-ChildItem $out -Recurse -Filter $romName) { $problems += "a ROM file: $romName" }
}

# Check PE header (x64), size, static CRT (no VC++ redistributable DLL), and zero embedded ROM slices
$bytes = [System.IO.File]::ReadAllBytes((Join-Path $out "gunball.exe"))
$pe = [BitConverter]::ToInt32($bytes, 0x3C)
if ([BitConverter]::ToUInt16($bytes, $pe + 4) -ne 0x8664) { $problems += "gunball.exe is not a 64-bit build" }
if ($bytes.Length -gt 16MB) { $problems += "gunball.exe is $([int]($bytes.Length / 1MB)) MB (larger than expected)" }

$text = [System.Text.Encoding]::ASCII.GetString($bytes)
if ($text -match "(?i)vcruntime\d+d?\.dll|msvcp\d+d?\.dll|ucrtbased\.dll") {
    $problems += "gunball.exe depends on Visual C++ runtime ($($Matches[0])): build with static runtime (/MT)"
}

# Scan against first 256 bytes of every ROM zip entry (>= 4 KB) to guarantee zero ROM data leaked into executable
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
$hay = [System.Text.Encoding]::GetEncoding(28591).GetString($bytes)
foreach ($romZip in "rom\gunball.zip", "rom\nitrobal.zip") {
    if (-not (Test-Path $romZip)) { continue }
    $archive = [System.IO.Compression.ZipFile]::OpenRead((Join-Path $root $romZip))
    foreach ($entry in $archive.Entries) {
        if ($entry.Length -lt 4096) { continue }
        $stream = $entry.Open()
        $head = New-Object byte[] 256
        [void]$stream.Read($head, 0, 256)
        $stream.Close()
        $needle = [System.Text.Encoding]::GetEncoding(28591).GetString($head)
        if ($hay.Contains($needle)) {
            $problems += "gunball.exe contains the start of $($entry.Name) from $romZip"
        }
    }
    $archive.Dispose()
}

if ($problems.Count -gt 0) {
    Remove-Item $out -Recurse -Force
    Write-Host "No package made:" -ForegroundColor Red
    $problems | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    exit 1
}

# Create .zip with forward-slash entry paths
$archive = [System.IO.Compression.ZipFile]::Open($zip, [System.IO.Compression.ZipArchiveMode]::Create)
foreach ($file in Get-ChildItem $out -Recurse -File) {
    $entry = "$name/" + $file.FullName.Substring($out.Length + 1).Replace("\", "/")
    [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $file.FullName, $entry,
        [System.IO.Compression.CompressionLevel]::Optimal)
}
$archive.Dispose()

Write-Host "Made $zip" -ForegroundColor Green
Get-ChildItem $out -Recurse -File | ForEach-Object {
    "  {0,-28} {1,12:N0} bytes" -f $_.FullName.Substring($out.Length + 1), $_.Length
}
