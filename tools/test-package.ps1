<#
.SYNOPSIS
Checks the archive from package.ps1: its files, the DLL's architecture and version, and the functions Notepad++ needs.
#>
[CmdletBinding()]
param(
    [ValidateSet('x64', 'x86', 'arm64')] [string]$Architecture = 'x64'
)

$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$archive = @(Get-ChildItem -Path (Join-Path $repository "artifacts\NppThemes-*-$Architecture.zip"))
if ($archive.Count -ne 1) {
    throw "Expected one archive for $Architecture in artifacts, found $($archive.Count)"
}
$folder = Join-Path ([System.IO.Path]::GetTempPath()) "nppthemes-package-$([guid]::NewGuid())"
try {
    Expand-Archive -LiteralPath $archive[0].FullName -DestinationPath $folder
    $files = @(Get-ChildItem -LiteralPath $folder -Recurse -Name | Sort-Object)
    $expected = @('LICENSE', 'NppThemes.dll', 'README.md', 'THIRD_PARTY_NOTICES.md')
    if (Compare-Object $files $expected) {
        throw "The archive holds $($files -join ', ')"
    }

    $dll = Join-Path $folder 'NppThemes.dll'
    $bytes = [System.IO.File]::ReadAllBytes($dll)
    $header = [System.BitConverter]::ToInt32($bytes, 0x3C)
    $machine = [System.BitConverter]::ToUInt16($bytes, $header + 4)
    $wanted = @{ x86 = 0x014C; x64 = 0x8664; arm64 = 0xAA64 }[$Architecture]
    if ($machine -ne $wanted) {
        throw ('The DLL is for machine 0x{0:X4}, not for {1}' -f $machine, $Architecture)
    }
    $version = (Get-Item -LiteralPath $dll).VersionInfo.FileVersion -replace '\.0$', ''
    if ($archive[0].Name -ne "NppThemes-$version-$Architecture.zip") {
        throw "The DLL has version $version, the archive is called $($archive[0].Name)"
    }
    $text = [System.Text.Encoding]::ASCII.GetString($bytes)
    foreach ($function in 'setInfo', 'getName', 'getFuncsArray', 'beNotified', 'messageProc', 'isUnicode') {
        if (-not $text.Contains("$function`0")) {
            throw "The DLL does not export $function"
        }
    }
    Write-Host "$($archive[0].Name) is fine"
} finally {
    Remove-Item -LiteralPath $folder -Recurse -Force -ErrorAction SilentlyContinue
}
