<#
.SYNOPSIS
Tests the plugin inside a real Notepad++.

.DESCRIPTION
Works in a portable copy under out\host-test and never touches an installed Notepad++. The scripts in tests\host drive
it, tests\HostDriver.cpp explains them. Pictures and logs stay in the folder for a look afterwards.

.EXAMPLE
.\tools\host-test.ps1 -Binaries out\build\x64\bin\Release -NotepadFolder 'C:\Program Files\Notepad++'
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$Binaries,
    # An unpacked portable Notepad++ or an installed one to copy from.
    [string]$NotepadFolder = 'C:\Program Files\Notepad++',
    [string]$Name = 'local',
    # Where on the desktop the window appears.
    [int]$Left = 40,
    [int]$Top = 40
)

$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$work = Join-Path $repository "out\host-test\$Name"
$app = Join-Path $work 'app'
if (Test-Path -LiteralPath $work) {
    Remove-Item -LiteralPath $work -Recurse -Force
}
New-Item -ItemType Directory -Path $app -Force | Out-Null

$binaryFolder = Resolve-Path -LiteralPath $Binaries
# Without its updater, an old version does not stop the test with an offer to update.
$skipped = 'plugins', 'updater', 'config.xml', 'session.xml', 'stylers.xml'
Get-ChildItem -LiteralPath $NotepadFolder -Force | Where-Object Name -NotIn $skipped |
    Copy-Item -Destination $app -Recurse -Force
New-Item -ItemType File -Path (Join-Path $app 'doLocalConf.xml') -Force | Out-Null
foreach ($plugin in 'NppThemes', 'HostDriver') {
    $folder = Join-Path $app "plugins\$plugin"
    New-Item -ItemType Directory -Path $folder -Force | Out-Null
    Copy-Item -LiteralPath (Join-Path $binaryFolder "$plugin.dll") -Destination $folder
    Copy-Item -LiteralPath (Join-Path $binaryFolder "$plugin.pdb") -Destination $folder -ErrorAction SilentlyContinue
}
$sample = Join-Path $work 'sample.py'
"import re`n`n# A comment`ndef first(name: str) -> int:`n    return len(name) + 42`n" | Set-Content -LiteralPath $sample -Encoding utf8

$problems = [System.Collections.Generic.List[string]]::new()
function Assert([bool]$Condition, [string]$Message) {
    if (-not $Condition) {
        $script:problems.Add($Message)
    }
}

function Invoke-Script([string]$Script) {
    $steps = (Get-Content -LiteralPath (Join-Path $repository "tests\host\$Script.txt") -Encoding utf8) -replace
        '^place \d+ \d+', "place $Left $Top"
    [System.IO.File]::WriteAllLines((Join-Path $work 'script.txt'), [string[]]$steps) # UTF-8 without a mark
    $log = Join-Path $work 'log.txt'
    Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
    $env:NPPTHEMES_TEST = Join-Path $work 'script.txt'
    $process = Start-Process -FilePath (Join-Path $app 'notepad++.exe') -PassThru `
        -ArgumentList '-multiInst', '-nosession', "`"$sample`""
    $null = $process.Handle # without it, the exit code is lost
    if (-not $process.WaitForExit(150000)) {
        Stop-Process -Id $process.Id -Force
        $script:problems.Add("${Script}: Notepad++ had to be stopped")
    } else {
        Assert ($process.ExitCode -eq 0) "${Script}: Notepad++ ended with code $($process.ExitCode)"
    }
    $lines = if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Encoding utf8 } else { @() }
    Copy-Item -LiteralPath $log -Destination (Join-Path $work "log-$Script.txt") -ErrorAction SilentlyContinue
    $lines | ForEach-Object { Write-Host "  $_" }
    Assert ($lines -contains 'done') "${Script}: the script did not reach its end"
    foreach ($line in $lines -match '^(could not|no window|no command|unknown step|exception)') {
        $script:problems.Add("${Script}: $line")
    }
    # "state name=value name=value ..."
    @($lines -match '^state ' | ForEach-Object {
            $state = @{}
            foreach ($pair in ($_ -split ' ' | Select-Object -Skip 1)) {
                $key, $value = $pair -split '=', 2
                $state[$key] = $value
            }
            $state
        })
}

function Get-Colors([string]$Theme) {
    $colors = (Get-Content -Raw -LiteralPath (Join-Path $repository "themes\$Theme.json") -Encoding utf8 | ConvertFrom-Json).colors
    @{ text = $colors.foreground; background = $colors.background }
}

function Assert-Theme($State, [string]$Theme, [string]$When) {
    $colors = Get-Colors $Theme
    Assert ($State.dark -eq '1') "$When`: dark mode is off"
    Assert ($State.text -eq $colors.text) "$When`: text is $($State.text) instead of $($colors.text)"
    Assert ($State.background -eq $colors.background) "$When`: background is $($State.background) instead of $($colors.background)"
}

function Assert-Same($State, $Before, [string]$When) {
    foreach ($key in 'dark', 'colors', 'text', 'background', 'menu', 'style') {
        Assert ($State[$key] -eq $Before[$key]) "$When`: $key is $($State[$key]) instead of $($Before[$key])"
    }
}

Write-Host "Notepad++ $((Get-Item -LiteralPath (Join-Path $app 'notepad++.exe')).VersionInfo.ProductVersion), first start"
$first = @(Invoke-Script '1-first-start')
if ($first.Count -eq 5) {
    Assert-Theme $first[1] 'modern-dark' 'Modern Dark'
    Assert-Theme $first[2] 'modern-light' 'Modern Light'
    Assert ($first[2].menu -eq '1') 'Modern Light: the menu bar is gone'
    Assert ($first[3].menu -eq '0') 'Merged: the menu bar is still there'
    Assert (($first[3].window -split ',')[1] -eq ($first[3].client -split ',')[1]) 'Merged: the title bar is still there'
    Assert-Theme $first[4] 'dracula' 'Dracula'
    Assert ($first[4].zoomed -eq '1' -and $first[4].menu -eq '0') 'Maximized: wrong state'
} else {
    $problems.Add("1-first-start: $($first.Count) states instead of 5")
}

Assert (Test-Path -LiteralPath (Join-Path $app 'plugins\Config\NppThemes\themes\my-dracula.json')) 'Save as: no file'

Write-Host 'Second start'
$second = @(Invoke-Script '2-restart')
if ($second.Count -eq 2) {
    Assert-Theme $second[0] 'dracula' 'After a restart'
    Assert ($second[0].menu -eq '0') 'After a restart: the menu bar is back'
    Assert-Same $second[1] $first[0] 'Undone'
} else {
    $problems.Add("2-restart: $($second.Count) states instead of 2")
}
$typed = Get-Content -LiteralPath (Join-Path $work 'log-1-first-start.txt') -Encoding utf8 | Where-Object { $_ -match '^documents ' }
Assert ($typed -eq 'documents 2 focus=caret') "Typing: $typed"
$options = Get-Content -LiteralPath (Join-Path $work 'log-2-restart.txt') -Encoding utf8 | Where-Object { $_ -match '^options ' }
Assert ($options -match 'failed=0$') "Options: $options"

Write-Host 'Third start'
$third = @(Invoke-Script '3-undone')
if ($third.Count -eq 1) {
    Assert-Same $third[0] $first[0] 'Undone, after a restart'
} else {
    $problems.Add("3-undone: $($third.Count) states instead of 1")
}

Write-Host 'Notification area'
$configuration = Join-Path $app 'config.xml'
$changed = [System.IO.File]::ReadAllText($configuration) -replace '(<GUIConfig name="TrayIcon">)[^<]*', '$1yes'
[System.IO.File]::WriteAllText($configuration, $changed)
$null = Invoke-Script '5-notification-area'
$seen = (Get-Content -LiteralPath (Join-Path $work 'log-5-notification-area.txt') -Encoding utf8) -match '^(windows|focus) '
$expected = 'windows main=1 themes=1', 'windows main=0 themes=0', 'windows main=1 themes=1', 'focus Scintilla',
'windows main=1 themes=0'
Assert (($seen -join '; ') -eq ($expected -join '; ')) "Notification area: $($seen -join '; ')"

if ($env:GITHUB_ACTIONS) {
    Write-Host 'High contrast'
    $contrast = @(Invoke-Script '4-high-contrast')
    if ($contrast.Count -eq 3) {
        Assert (($contrast.menu -join '') -eq '010') "High contrast: the menu bar was $($contrast.menu -join ', ')"
    } else {
        $problems.Add("4-high-contrast: $($contrast.Count) states instead of 3")
    }
}

if ($problems.Count -gt 0) {
    $problems | ForEach-Object { Write-Host "PROBLEM $_" }
    throw "$($problems.Count) problems. Pictures and logs are in $work"
}
Write-Host "Everything as expected. Pictures are in $work"
