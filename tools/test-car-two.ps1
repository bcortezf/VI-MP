# Game test, two games: a remote player's car. Larp 1 goes the autotest route with its car parts (a car made in
# front of it: car_try=model, get in, drive, get out); Larp 2 observes it from 40 m up (top_cam) and measures the
# copy of the car it made: "observe: remote car" (off its pose, how far it rose above it, the driver in its seat).
# Both with players_only=1 (the default), so no car of the game's own stands where the copy appears.
#
#   powershell -ExecutionPolicy Bypass -File tools\test-car-two.ps1 [-Minutes 16]
param([int]$Minutes = 16)
$ErrorActionPreference = 'Stop'
& powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'autotest-dos.ps1') -Move lead -Minutes $Minutes -Label car-two `
    -Extra 'VIMP_TOP_CAM=40' -Extra1 'VIMP_AUTOTEST_CAR=1;VIMP_CAR_TRY=model'
$d = Get-ChildItem (Join-Path (Split-Path $PSScriptRoot -Parent) 'runs\autotest') -Directory | Sort-Object Name | Select-Object -Last 1
"== $($d.Name)"
foreach ($f in 'vimp-ruta.log', 'vimp-observa.log') {
    $log = Join-Path $d.FullName $f
    if (Test-Path $log) { Select-String -Path $log -Pattern "autotest: part '(enter the car|drive|leave the car|get out)|observe: remote car|vehicle [0-9]+|hidden|shown again|car: spawnVehicle" | ForEach-Object { "$f  $($_.Line)" } }
}
'Pass: Larp 2 made the car (created in ... ms), its driver sat in it (driver in its seat near 100%), the car stayed'
'on its pose (rose above it well under 0.5 m) and nobody was hidden for long.'
