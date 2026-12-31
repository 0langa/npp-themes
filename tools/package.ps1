<#
.SYNOPSIS
Packs the built plugin the way Notepad++'s Plugins Admin expects it: the DLL lies at the top of the archive.
#>
[CmdletBinding()]
param(
    [ValidateSet('x64', 'x86', 'arm64')] [string]$Architecture = 'x64'
)

$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$dll = Join-Path $repository "out\build\$Architecture\bin\Release\NppThemes.dll"
if (-not (Test-Path -LiteralPath $dll)) {
    throw "Build the plugin first, $dll does not exist"
}
$version = (Get-Item -LiteralPath $dll).VersionInfo.FileVersion -replace '\.0$', ''
$folder = Join-Path $repository 'artifacts'
New-Item -ItemType Directory -Path $folder -Force | Out-Null
$archive = Join-Path $folder "NppThemes-$version-$Architecture.zip"
$files = $dll, (Join-Path $repository 'README.md'), (Join-Path $repository 'LICENSE'),
(Join-Path $repository 'THIRD_PARTY_NOTICES.md')
Compress-Archive -LiteralPath $files -DestinationPath $archive -CompressionLevel Optimal -Force
[pscustomobject]@{ Archive = $archive; SHA256 = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash }
