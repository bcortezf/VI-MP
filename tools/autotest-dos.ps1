# The real test, two games (a test tool: it sets VIMP_DEV=1): Larp 2 observes (VIMP_OBSERVE=1: it stands beside the
# remote player and measures it) and Larp 1 goes along the autotest route. It measures what another player sees
# over the network (120 ms delay), not the mirror. Screenshots of both windows; closes both games; everything in
# runs\autotest\<date>-dos. Its own vimp-server on -Server (7799 by default; 7788 may be someone else's).
#
#   powershell -ExecutionPolicy Bypass -File tools\autotest-dos.ps1 [-Move lead] [-Minutes 16] [-Label x] [-Extra 'Larp 2'] [-Extra1 'Larp 1']
param([string]$Move = 'lead', [int]$Minutes = 16, [string]$Label = '', [string]$Extra = '', [string]$Extra1 = '', [string]$Res1 = '1920x1080', [string]$Fps1 = '60', [string]$Server = '127.0.0.1:7799')
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent  # the checkout this script is in (C:\Projects\ViMP-sync or any other)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W2 {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  public static void Tap(byte vk) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0x0008, UIntPtr.Zero); System.Threading.Thread.Sleep(120);
    keybd_event(vk, sc, 0x0008 | 0x0002, UIntPtr.Zero);
  }
}
'@
$lock = 'C:\Projects\VIctory-runs\JUEGO-EN-USO.txt'
$stamp = Get-Date -Format yyyyMMdd-HHmmss
$out = "$repo\runs\autotest\$stamp-dos-$Move"
New-Item -ItemType Directory -Force $out | Out-Null
function Note($t) { $l = "[$(Get-Date -Format HH:mm:ss)] $t"; $l; Add-Content "$out\autotest.txt" $l }

$waited = 0
while ((Test-Path $lock) -or (Test-Path ($lock -replace '\.txt$', '2.txt')) -or (Get-Process larp -ErrorAction SilentlyContinue)) {
    if ($waited -eq 0) { Note 'A game is open or JUEGO-EN-USO exists: waiting.' }
    Start-Sleep 10; $waited += 10
    if ($waited -ge 600) { Note 'Still busy after 10 min: no test.'; exit 2 }
}
"ViMP autotest with two games, thread sincronizacion - $(Get-Date -Format s)" | Set-Content $lock

# Our vimp.asi: another thread may have installed its own. With the lock taken, this checkout's goes in.
$own = "$repo\build\client\Release\vimp.asi"; $inst = 'C:\Projects\VIctory-runs\larp-runtime\mods\vimp.asi'
if ((Test-Path $own) -and ((-not (Test-Path $inst)) -or (Get-FileHash $own).Hash -ne (Get-FileHash $inst).Hash)) {
    Copy-Item $own $inst -Force; Note 'vimp.asi installed (the one in mods was not this checkout''s)'
}
Note ("vimp.asi " + (Get-FileHash $inst).Hash.Substring(0, 12))

# Our own vimp-server on $Server, unless one already answers there (stopped at the end only if we started it).
$srvHost, $srvPort = $Server.Split(':')
$script:ownServer = $null
if (-not (Get-NetUDPEndpoint -LocalPort ([int]$srvPort) -ErrorAction SilentlyContinue)) {
    $exe = "$repo\target\release\vimp-server.exe"
    if (-not (Test-Path $exe)) { Note "No $exe (cargo build --release): no test."; Remove-Item $lock; exit 2 }
    $script:ownServer = Start-Process $exe -ArgumentList '--bind', $Server -PassThru -WindowStyle Hidden -RedirectStandardOutput "$out\server.log"
    Start-Sleep 2
    Note "vimp-server on $Server, pid $($script:ownServer.Id)"
} else { Note "A server already listens on ${Server}, using it" }
$cfg = Get-Content "$env:LOCALAPPDATA\AmericasLauncher\instances.json" -Raw | ConvertFrom-Json

function Start-Larp($name, $data, $cache, $more) {
    $p = $cfg.Profiles | Where-Object Name -eq $name | Select-Object -First 1
    $runner = $p.RunnerFolder; $bin = Join-Path $runner 'bin'
    $envs = [ordered]@{
        LARP_DATA_DIR = $data; LARP_CACHE_DIR = $cache
        LARP_CONTROLS = $(if ($p.Controls -eq 'mnk') { 'mnk' } else { 'pad' }); LARP_PROMPTS = $(if ($p.Controls -eq 'mnk') { 'keys' } else { 'xbox' })
        LARP_RESOLUTION = $p.Resolution; LARP_FRAME_RATE = $p.FrameRate; LARP_UPSCALER = $p.Upscaler
        LARP_TEXTURE_DETAIL = $p.TextureDetail; LARP_FIRST_PERSON = $(if ($p.FirstPerson) { 'on' } else { 'off' }); NO_COLOR = '1'
    }
    if ($p.Upscaler -ne 'off') { $envs.LARP_UPSCALER_SCALE = $p.UpscalerMode }
    if ($p.FrameGeneration -and $p.FrameGeneration -ne 'off') { $envs.LARP_FRAME_GENERATION = $p.FrameGeneration; $envs.LARP_FRAME_GENERATOR = $p.FrameGenerator }
    $dlss = $p.DlssFolder; $sl = 'C:\Projects\VIctory-Raptor\nvidia-sdk\Streamline\bin\x64'
    if (-not $dlss -and (Test-Path "$bin\dlss")) { $dlss = "$bin\dlss" }
    if (-not $dlss -and ($p.Upscaler -eq 'dlss' -or ($p.FrameGeneration -ne 'off' -and $p.FrameGenerator -eq 'dlss')) -and (Test-Path $sl)) { $dlss = $sl }
    if ($dlss) { $envs.LARP_DLSS_PATH = $dlss }
    if (Test-Path "$bin\fsr") { $envs.LARP_FSR_PATH = "$bin\fsr" }
    if (Test-Path "$bin\shader-replace") { $envs.LARP_SHADER_REPLACE = "$bin\shader-replace" }
    if ($p.Controls -eq 'mnk' -and (Test-Path "$runner\controls.ini")) { $envs.LARP_CONTROLS_INI = "$runner\controls.ini" }
    foreach ($line in ("$($p.ExtraEnv)" -split "`n")) { $t = $line.Trim(); $i = $t.IndexOf('='); if ($i -gt 0 -and -not $t.StartsWith('#')) { $envs[$t.Substring(0, $i).Trim()] = $t.Substring($i + 1).Trim() } }
    $envs.VIMP_SERVER = $Server; $envs.VIMP_NAME = $name; $envs.VIMP_DEV = '1'
    foreach ($k in $more.Keys) { $envs[$k] = $more[$k] }
    $safe = $name -replace '[^A-Za-z0-9]', ''
    $envs.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content "$out\entorno-$safe.txt"
    $psi = New-Object System.Diagnostics.ProcessStartInfo 'cmd.exe', "/d /c `"`"$bin\larp.exe`" run `"$($cfg.GameExe)`" --console series-$(if ($p.Console -eq 's') { 's' } else { 'x' }) --execute > `"$out\larp-$safe.log`" 2>&1`""
    $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = $bin
    foreach ($k in @($psi.EnvironmentVariables.Keys)) { if ($k -like 'LARP_*' -or $k -like 'VIMP_*') { $psi.EnvironmentVariables.Remove($k) } }
    foreach ($e in $envs.GetEnumerator()) { $psi.EnvironmentVariables[$e.Key] = "$($e.Value)" }
    $before = @(Get-Process larp -ErrorAction SilentlyContinue | ForEach-Object Id)
    [System.Diagnostics.Process]::Start($psi) | Out-Null
    $deadline = (Get-Date).AddSeconds(60)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep 1
        $new = Get-Process larp -ErrorAction SilentlyContinue | Where-Object { $before -notcontains $_.Id } | Select-Object -First 1
        if ($new) { return $new.Id }
    }
    throw "$name larp did not start"
}
function Win($id) { $p = Get-Process -Id $id -ErrorAction SilentlyContinue; if ($p -and $p.MainWindowHandle -ne 0) { $p.MainWindowHandle } else { [IntPtr]::Zero } }
function Front($id) {
    $h = Win $id; if ($h -eq [IntPtr]::Zero) { return $false }
    [W2]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [W2]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)  # Alt: lets us take the focus
    [W2]::ShowWindow($h, 9) | Out-Null; [W2]::SetForegroundWindow($h) | Out-Null
    $f = 0; [W2]::GetWindowThreadProcessId([W2]::GetForegroundWindow(), [ref]$f) | Out-Null; return $f -eq $id
}
function Shot($id, $name) {
    $h = Win $id; if ($h -eq [IntPtr]::Zero) { return }
    $r = New-Object W2+RECT; [W2]::GetWindowRect($h, [ref]$r) | Out-Null
    $w = $r.R - $r.L; $hh = $r.B - $r.T; if ($w -lt 100 -or $hh -lt 100) { return }
    $bmp = New-Object System.Drawing.Bitmap $w, $hh; $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size); $bmp.Save("$out\$name.png", [System.Drawing.Imaging.ImageFormat]::Png); $g.Dispose(); $bmp.Dispose()
}
function LogText($path) { if (Test-Path $path) { Get-Content $path -Raw } else { '' } }
# Until the game reaches the world (ViMP starts): Space (PLAYER) and sometimes Enter, its window in front.
function Enter-World($id, $logPath, $what, $maxSec) {
    $keys = 0; $t0 = Get-Date
    while (((Get-Date) - $t0).TotalSeconds -lt $maxSec) {
        Start-Sleep 8
        if ((LogText $logPath) -match 'ViMP client up') { Note "$what in the world"; return $true }
        if (-not (Get-Process -Id $id -ErrorAction SilentlyContinue)) { Note "$what closed"; return $false }
        if (Front $id) { $keys++; $k = if ($keys % 3 -eq 0) { 0x0D } else { 0x20 }; [W2]::Tap($k) }
    }
    Note "$what did not reach the world"; return $false
}

$runner = 'C:\Projects\VIctory-runs\larp-runtime'; $mods = "$runner\mods"
$log2 = "vimp-dos-obs-$stamp.log"; $log1 = "vimp-dos-ruta-$stamp.log"
$more2 = @{ VIMP_LOG = $log2; VIMP_OBSERVE = '1'; VIMP_MIRROR = '0'; VIMP_MOVE = $Move; VIMP_RECORD = '0' }
# Larp 1 lighter than its profile (4K, frame generation): with two games open it ran too slow to run or jump.
$more1 = @{ VIMP_LOG = $log1; VIMP_AUTOTEST = '1'; VIMP_MIRROR = '1'; VIMP_MOVE = $Move; VIMP_JUMP_MODE = '5'; LARP_RESOLUTION = $Res1; LARP_FRAME_RATE = $Fps1; LARP_FRAME_GENERATION = 'off' }
foreach ($kv in ($Extra -split ';')) { $i = $kv.IndexOf('='); if ($i -gt 0) { $more2[$kv.Substring(0, $i).Trim()] = $kv.Substring($i + 1).Trim() } }
# Extra1: settings for Larp 1 (the route), e.g. VIMP_AUTOTEST_WEAPON=1
foreach ($kv in ($Extra1 -split ';')) { $i = $kv.IndexOf('='); if ($i -gt 0) { $more1[$kv.Substring(0, $i).Trim()] = $kv.Substring($i + 1).Trim() } }

$ok = $false; $p1 = $null; $p2 = $null
try {
    $p2 = Start-Larp 'Larp 2' "$runner\instances\Larp2\data" "$runner\instances\Larp2\cache" $more2
    Note "Larp 2 (observer) open, pid $p2"
    if (-not (Enter-World $p2 "$mods\$log2" 'Larp 2' 300)) { throw 'Larp 2' }
    $p1 = Start-Larp 'Larp 1' "$runner\data" "$runner\cache" $more1
    Note "Larp 1 (route) open, pid $p1"
    if (-not (Enter-World $p1 "$mods\$log1" 'Larp 1' 300)) { throw 'Larp 1' }
    Front $p1 | Out-Null
    $deadline = (Get-Date).AddMinutes($Minutes); $n = 0; $last = Get-Date '2000-01-01'
    while ((Get-Date) -lt $deadline) {
        Start-Sleep 2
        $t1 = LogText "$mods\$log1"
        if (((Get-Date) - $last).TotalSeconds -ge 25 -and $t1 -match 'autotest: start') { $n++; Shot $p2 ('obs-{0:D2}' -f $n); Shot $p1 ('ruta-{0:D2}' -f $n); $last = Get-Date }
        if ($t1 -match 'autotest: done') { $ok = $true; Start-Sleep 5; break }
        if (-not (Get-Process -Id $p1 -ErrorAction SilentlyContinue) -or -not (Get-Process -Id $p2 -ErrorAction SilentlyContinue)) { Note 'A game closed by itself.'; break }
    }
    Shot $p2 'obs-final'
} catch { Note "Failed: $_" }
finally {
    Get-Process larp -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 2
    if ($script:ownServer) { Stop-Process -Id $script:ownServer.Id -Force -ErrorAction SilentlyContinue }
Remove-Item $lock -ErrorAction SilentlyContinue
    Copy-Item "$mods\$log1" "$out\vimp-ruta.log" -ErrorAction SilentlyContinue
    Copy-Item "$mods\$log2" "$out\vimp-observa.log" -ErrorAction SilentlyContinue
}
Note $(if ($ok) { 'Test done.' } else { 'Not done.' })
$sum = @()
if (Test-Path "$out\vimp-ruta.log") { $sum += Select-String -Path "$out\vimp-ruta.log" -Pattern 'autotest: (part|done)' | ForEach-Object Line }
if (Test-Path "$out\vimp-observa.log") { $sum += Select-String -Path "$out\vimp-observa.log" -Pattern 'observe:|created in|welcome|population:|vehicle [0-9]|hidden|shown again' | ForEach-Object Line }
$sum | Set-Content "$out\resumen.txt"
Note "Results in $out"
$sum | Select-String 'observe: summary|autotest: done' | Select-Object -Last 3
