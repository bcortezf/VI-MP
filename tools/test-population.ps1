# Game test, one game: does players_only=1 empty the world? Two runs of the autotest route (8 min each), the game's
# own population on (players_only=0) and off (players_only=1), and the "population:" counts of each side by side:
# the used slots of the game's ped and vehicle pools (players and copies included), before the first clear,
# 10 s after it and every 60 s.
#
#   powershell -ExecutionPolicy Bypass -File tools\test-population.ps1 [-Minutes 8]
param([int]$Minutes = 8)
$ErrorActionPreference = 'Stop'
$at = Join-Path $PSScriptRoot 'autotest.ps1'
$runs = @()
foreach ($on in '0', '1') {
    & powershell -ExecutionPolicy Bypass -File $at -Move lead -Minutes $Minutes -Label "population-$on" -Extra "VIMP_PLAYERS_ONLY=$on" |
        Select-String 'Results in|not done|closed by itself' | ForEach-Object { $_.Line }
    $runs += Get-ChildItem (Join-Path (Split-Path $PSScriptRoot -Parent) 'runs\autotest') -Directory | Sort-Object Name | Select-Object -Last 1
}
foreach ($i in 0, 1) {
    "== players_only=$i ($($runs[$i].Name))"
    $log = Join-Path $runs[$i].FullName 'vimp.log'
    if (Test-Path $log) { Select-String -Path $log -Pattern 'population: ' | ForEach-Object { $_.Line } } else { '  no vimp.log' }
}
'Pass: with players_only=1, 10 s after clearing, people and vehicles are down to the players and their copies'
'(a handful), against tens or hundreds with players_only=0.'
