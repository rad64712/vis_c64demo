# Builds Release, tests it and writes build\vis_c64demo-<version>.zip and its SHA-256.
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
$logs = "$build\package-logs"
New-Item -ItemType Directory -Force $logs | Out-Null

# Runs programs side by side, each with its own log, and stops if one of them fails.
function Invoke-Checks([string[]]$Commands) {
    $running = foreach ($command in $Commands) {
        $name, $arguments = $command -split ' ', 2
        $log = "$logs\$($command -replace '[^\w]+', '_')"
        $options = @{ FilePath = "$bin\$name.exe"; PassThru = $true; NoNewWindow = $true
                      WorkingDirectory = $logs # some of them save pictures
                      RedirectStandardOutput = "$log.txt"; RedirectStandardError = "$log.err.txt" }
        if ($arguments) { $options.ArgumentList = $arguments }
        $process = Start-Process @options
        $null = $process.Handle # without this, the exit code gets lost
        @{ Command = $command; Process = $process; Log = $log }
    }
    $failed = foreach ($check in $running) {
        $check.Process.WaitForExit()
        if ($check.Process.ExitCode) {
            Get-Content "$($check.Log).txt", "$($check.Log).err.txt" | Select-String FAIL | Out-Host
            $check.Command
        } else {
            Write-Host "passed: $($check.Command)"
        }
    }
    if ($failed) { throw "Failed: $($failed -join '; '). See $logs" }
}

# About four at a time: more would only slow each other down, and some measure their speed.
Invoke-Checks 'effect_test --part 1', 'effect_test --part 2', 'effect_test --part 3',
    'demo_test --part 11'
Invoke-Checks 'fb_test', 'audio_test --part 1 --scale mp3', 'audio_test --part 2',
    'demo_test --part 1', 'demo_test --part 2'
Invoke-Checks (3..6 | ForEach-Object { "demo_test --part $_" })
Invoke-Checks (7..10 | ForEach-Object { "demo_test --part $_" })
Invoke-Checks 'config_test'
Invoke-Checks 'host --signal silence --frames 40',
    'host --signal quiet --frames 40',
    'host --signal kick --frames 40 --says 2,48000', # what in_mp4 makes Winamp say
    'host --signal kick --frames 40 --says 1,44100',
    'host --signal kick --frames 40 --says 1000,2',
    'host --signal kick --frames 300 --title - --file C:\Music\No-Tags.mp3',
    'host --signal kick --frames 40 --title -',
    'host --signal kick --title Package --frames 300 --pause 200@4500'

$stage = "$build\package"
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$bin\vis_c64demo.dll" $stage
# The pictures are not in the zip, so take them out of the text.
$readme = [IO.File]::ReadAllText("$root\README.md")
$short = $readme -replace '(?s)<!-- pictures -->.*?<!-- /pictures -->\s*', ''
if ($short -eq $readme) { throw 'No pictures found in README.md' }
[IO.File]::WriteAllText("$stage\README.md", $short)
$built = (Get-Item "$bin\vis_c64demo.dll").VersionInfo.FileVersion
if ($built -ne $version) { throw "The DLL says version $built, not $version" }
Copy-Item "$root\LICENSE" "$stage\LICENSE.txt"
Copy-Item "$root\THIRD-PARTY-NOTICES.txt" $stage

# Named one by one, so nothing left over in the folder gets into the zip.
$files = 'vis_c64demo.dll', 'README.md', 'LICENSE.txt', 'THIRD-PARTY-NOTICES.txt' |
    ForEach-Object { "$stage\$_" }
$zip = "$build\vis_c64demo-$version.zip"
Compress-Archive -Path $files -DestinationPath $zip -Force
# In the format of sha256sum.
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
[IO.File]::WriteAllText("$zip.sha256", "$hash  vis_c64demo-$version.zip`n")
Write-Output "Created $zip" "SHA-256 $hash"
