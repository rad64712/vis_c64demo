# Builds Release, tests it and writes build\vis_c64demo-<version>.zip.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build'

if ((Get-Content "$root\CMakeLists.txt" -Raw) -notmatch 'project\(vis_c64demo VERSION ([\d.]+)') {
    throw 'No version found in CMakeLists.txt'
}
$version = $Matches[1]

cmake -S $root -B $build -A Win32
if ($LASTEXITCODE) { throw 'Configuring failed' }
cmake --build $build --config Release --parallel
if ($LASTEXITCODE) { throw 'The build failed' }

$bin = "$build\bin\Release"
& "$bin\fb_test.exe"
if ($LASTEXITCODE) { throw 'The framebuffer test failed' }
& "$bin\effect_test.exe"
if ($LASTEXITCODE) { throw 'The effect test failed' }
& "$bin\audio_test.exe" --scale mp3
if ($LASTEXITCODE) { throw 'The beat detection test failed' }
foreach ($signal in 'sine', 'quiet', 'silence') {
    & "$bin\host.exe" --signal $signal --frames 40 --save 30 --out "$build\package-frames"
    if ($LASTEXITCODE) { throw "The host check with '$signal' failed" }
}

$stage = "$build\package"
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$bin\vis_c64demo.dll" $stage
Copy-Item "$root\README.md" $stage
Copy-Item "$root\LICENSE" "$stage\LICENSE.txt"
Copy-Item "$root\THIRD-PARTY-NOTICES.txt" $stage

# Named one by one, so nothing left over in the folder gets into the zip.
$files = 'vis_c64demo.dll', 'README.md', 'LICENSE.txt', 'THIRD-PARTY-NOTICES.txt' |
    ForEach-Object { "$stage\$_" }
$zip = "$build\vis_c64demo-$version.zip"
Compress-Archive -Path $files -DestinationPath $zip -Force
Write-Output "Created $zip"
