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
$sounds = [System.Collections.Generic.List[string]]::new()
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
    foreach ($line in $lines -match '^sound') {
        $script:sounds.Add("${Script}: $line")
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

function Get-Lines([string]$Script, [string]$Pattern) {
    @((Get-Content -LiteralPath (Join-Path $work "log-$Script.txt") -Encoding utf8) -match $Pattern)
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

# "look name=value|name=value|..."
function Assert-SameLook([string]$Look, [string]$Before, [string]$When) {
    $was = $Before -split '\|'
    $is = $Look -split '\|'
    $changes = @(for ($i = 0; $i -lt [Math]::Max($was.Count, $is.Count); ++$i) {
            if ($is[$i] -ne $was[$i]) { "$($is[$i]) instead of $($was[$i])" }
        })
    Assert ($Look -and $changes.Count -eq 0) "$When`: $($changes -join ', ')"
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
$untouched = Get-Lines '1-first-start' '^look '
$looks = Get-Lines '2-restart' '^look '
if ($second.Count -eq 3 -and $looks.Count -eq 4) {
    Assert-Theme $second[0] 'dracula' 'After a restart'
    Assert ($second[0].menu -eq '0') 'After a restart: the menu bar is back'
    Assert ($looks[0] -ne $untouched) 'Options changed in the window: no difference'
    Assert-Same $second[1] $first[0] 'Own look'
    Assert-SameLook $looks[1] $untouched 'Own look'
    Assert-SameLook $looks[2] $looks[0] 'The next theme after the own look'
    Assert-Same $second[2] $first[0] 'Undone'
    Assert-SameLook $looks[3] $untouched 'Undone'
} else {
    $problems.Add("2-restart: $($second.Count) states instead of 3, $($looks.Count) looks instead of 4")
}
$typed = Get-Lines '1-first-start' '^documents '
Assert ("$typed" -eq 'documents 2 focus=caret') "Typing: $typed"
$options = Get-Lines '2-restart' '^options '
Assert ("$options" -match 'failed=0$') "Options: $options"
if (Get-Lines '2-restart' '^menu left out') {
    Write-Host '  Menus are not tested here, only in Windows Sandbox and on GitHub. tests\MenuFade.h explains why.'
} else {
    $texts = Get-Lines '2-restart' '^texts '
    Assert (@($texts -match '^texts entries=[1-9]\d* blank=0$').Count -eq 4) "Menus: $($texts -join ', ')"
}

Write-Host 'Third start'
$third = @(Invoke-Script '3-undone')
if ($third.Count -eq 1) {
    Assert-Same $third[0] $first[0] 'Undone, after a restart'
    Assert-SameLook (Get-Lines '3-undone' '^look ') $untouched 'Undone, after a restart'
} else {
    $problems.Add("3-undone: $($third.Count) states instead of 1")
}

Write-Host 'Presets'
$presets = @(Invoke-Script '7-presets')
$looks = Get-Lines '7-presets' '^look '
if ($presets.Count -eq 6 -and $looks.Count -eq 6) {
    Assert-Same $presets[0] $first[0] 'Saved without a theme'
    Assert-Theme $presets[1] 'github-light' 'The preset Work'
    Assert-Theme $presets[2] 'dracula' 'The preset Night'
    Assert ($presets[2].menu -eq '0') 'The preset Night: the title bar is not merged'
    for ($i = 0; $i -lt 3; ++$i) {
        $name = ('plain', 'work', 'night')[$i]
        Assert-Same $presets[$i + 3] $presets[$i] "The preset $name again"
        Assert-SameLook $looks[$i + 3] $looks[$i] "The preset $name again"
    }
    # It is always night when night begins at the same time as day.
    $settings = Join-Path $app 'plugins\Config\NppThemes\settings.json'
    $changed = [System.IO.File]::ReadAllText($settings) -replace '"mode": "off"', '"mode": "time"' -replace
    '"(dayStart|nightStart)": "[\d:]+"', '"$1": "12:00"' -replace '"darkPreset": ""', '"darkPreset": "night"'
    [System.IO.File]::WriteAllText($settings, $changed)
    $turn = @(Invoke-Script '8-turn')
    $looksAtNight = Get-Lines '8-turn' '^look '
    if ($turn.Count -eq 2 -and $looksAtNight.Count -eq 2) {
        Assert-Same $turn[0] $presets[2] 'Started at night'
        Assert-SameLook $looksAtNight[0] $looks[2] 'Started at night'
        Assert-Same $turn[1] $first[0] 'Undone after presets'
        Assert-SameLook $looksAtNight[1] $untouched 'Undone after presets'
    } else {
        $problems.Add("8-turn: $($turn.Count) states instead of 2, $($looksAtNight.Count) looks instead of 2")
    }
    $crashed = @(Invoke-Script '9-after-a-crash')
    if ($crashed.Count -eq 1) {
        Assert-Same $crashed[0] $first[0] 'Undone before a crash'
        Assert-SameLook (Get-Lines '9-after-a-crash' '^look ') $untouched 'Undone before a crash'
    } else {
        $problems.Add("9-after-a-crash: $($crashed.Count) states instead of 1")
    }
    $listed = "$(Get-Lines '8-turn' '^commands ')"
    Assert ($listed -match '\|\*&3  night\|') "Menu of the presets at night: $listed"
} else {
    $problems.Add("7-presets: $($presets.Count) states instead of 6, $($looks.Count) looks instead of 6")
}
$chosen = (Get-Lines '7-presets' '^chosen ') -replace '^chosen Presets\|?', '' -join '; '
Assert ($chosen -eq 'Preset night; Preset plain; Preset work; Preset night; ') "Presets in use: $chosen"
$menu = (Get-Lines '7-presets' '^commands ')
$rest = '|&Next preset|&Save or manage presets' + [char]0x2026
Assert ($menu[0] -eq "commands *&1  plain|$rest") "Menu of the presets: $($menu[0])"
Assert ($menu[1] -eq "commands &1  plain|&2  work|*&3  night|$rest") "Menu of the presets: $($menu[1])"
$sizes = (Get-Lines '7-presets' '^editor ') -replace '^.*-> ', '' -join ' '
Assert ($sizes -match '^\d+ 14 10$' -and $sizes -notmatch '^14') "Font sizes of the presets: $sizes"

Write-Host 'Own styles'
$styles = Join-Path $app 'stylers.xml'
$python = '<LexerType name="python" desc="Python" ext="'
$changed = [System.IO.File]::ReadAllText((Join-Path $app 'stylers.model.xml')) -replace
'(name="Default Style" styleID="32" fgColor=)"000000" bgColor="FFFFFF"', '$1"112233" bgColor="FFF8E0"' -replace
$python, "${python}snake"
[System.IO.File]::WriteAllText($styles, $changed)
$own = @(Invoke-Script '6-own-styles')
$looks = Get-Lines '6-own-styles' '^look '
if ($own.Count -eq 4 -and $looks.Count -eq 2) {
    Assert ($own[0].text -eq '#112233' -and $own[0].background -eq '#fff8e0') 'Own styles: not in use'
    Assert-Same $own[1] $first[0] 'Own look instead of own styles'
    Assert-Same $own[2] $first[0] 'Own look after a theme'
    Assert-Same $own[3] $own[0] 'Own styles brought back'
    Assert-SameLook $looks[1] $looks[0] 'Own styles brought back'
} else {
    $problems.Add("6-own-styles: $($own.Count) states instead of 4, $($looks.Count) looks instead of 2")
}
foreach ($name in 'NppThemes', 'Default (as installed)') {
    $content = Get-Content -Raw -LiteralPath (Join-Path $app "themes\$name.xml") -Encoding utf8
    Assert $content.Contains("${python}snake") "Own styles: $name.xml lacks a file extension of the user"
}
Assert ([System.IO.File]::ReadAllText($styles).Contains('fgColor="112233" bgColor="FFF8E0"')) 'Own styles: the file was changed'

Write-Host 'Notification area'
$configuration = Join-Path $app 'config.xml'
$changed = [System.IO.File]::ReadAllText($configuration) -replace '(<GUIConfig name="TrayIcon">)[^<]*', '$1yes'
[System.IO.File]::WriteAllText($configuration, $changed)
$null = Invoke-Script '5-notification-area'
$seen = Get-Lines '5-notification-area' '^(windows|focus) '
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

# Windows answers a key that a text field does not know. Nothing else may make a sound.
Assert (($sounds -join '; ') -eq '1-first-start: sound 0 after chord n') "Sounds: $($sounds -join '; ')"

if ($problems.Count -gt 0) {
    $problems | ForEach-Object { Write-Host "PROBLEM $_" }
    throw "$($problems.Count) problems. Pictures and logs are in $work"
}
Write-Host "Everything as expected. Pictures are in $work"
