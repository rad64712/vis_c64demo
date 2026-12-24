# Copies the built plugin into the Winamp test copy, and nowhere else.
param([ValidateSet('Debug', 'Release')][string]$Config = 'Release')
$ErrorActionPreference = 'Stop'

$source = Join-Path $PSScriptRoot "..\build\bin\$Config\vis_c64demo.dll"
$plugins = 'C:\dev\winamp-test\Plugins'

if (Get-Process winamp -ErrorAction SilentlyContinue) {
    Write-Output 'Winamp is running. Close it first: a loaded DLL is locked.'
    exit 1
}
if (-not (Test-Path $source)) { Write-Output "Not built: $source"; exit 1 }
if (-not (Test-Path $plugins)) { Write-Output "Not found: $plugins"; exit 1 }

Copy-Item $source $plugins
Write-Output "Copied the $Config build to $plugins"
