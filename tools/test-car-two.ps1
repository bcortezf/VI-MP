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
# The copy's own measure, once a second ("car N: off its pose X m (max Y) across, A m above our ground (max B),
# its pose P m; K put back at once"): the verdict. Floating is the copy standing higher above our ground than its
# pose does (A - P); jumping is being put back at once (K) or far off across (Y).
$obs = Join-Path $d.FullName 'vimp-observa.log'
$rows = @()
if (Test-Path $obs) {
    foreach ($m in Select-String -Path $obs -Pattern 'car \d+: off its pose ([\d.]+) m \(max ([\d.]+)\) across, (-?[\d.]+) m above our ground \(max (-?[\d.]+)\), its pose (-?[\d.]+) m; (\d+) put back') {
        $g = $m.Matches[0].Groups
        $rows += [pscustomobject]@{ Off = [double]$g[1].Value; OffMax = [double]$g[2].Value; Agl = [double]$g[3].Value; Pose = [double]$g[5].Value; Snaps = [int]$g[6].Value }
    }
}
if (-not $rows) { 'FAIL: no "car N:" measure in vimp-observa.log (no copy of the car, or an old vimp.asi)'; exit 1 }
$float = ($rows | ForEach-Object { $_.Agl - $_.Pose } | Measure-Object -Average -Maximum)
$snaps = ($rows | Measure-Object Snaps -Sum).Sum
$offMax = ($rows | Measure-Object OffMax -Maximum).Maximum
"copy above its pose's height: avg {0:N2} m, max {1:N2} m; put back at once {2} times in {3} s; off across up to {4:N2} m" -f `
    $float.Average, $float.Maximum, $snaps, $rows.Count, $offMax
$ok = $float.Average -lt 0.3 -and $float.Maximum -lt 0.6 -and $snaps -le [Math]::Max(2, $rows.Count / 30) -and $offMax -lt 4
if ($ok) { 'PASS: the copy drove on our ground, near its pose, without jumping' } else { 'FAIL: floating (above its pose by 0.3 m or more), jumping (put back at once) or far off its pose' }
'Also by eye: Larp 2 made the car (created in ... ms) and its driver sat in it (driver in its seat near 100%).'
