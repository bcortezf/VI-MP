# ViMP's game test, with nobody playing (a test tool: it sets VIMP_DEV=1).
# Opens Larp 1 with its launcher profile's environment (instances.json) and VIMP_AUTOTEST=1: vimp.asi takes the
# player along a fixed route (standing, jumps, walk, zigzag run, sprint) and measures the mirror in each part.
# Takes screenshots, waits for "autotest: done", closes the game and leaves everything in runs\autotest\<date>.
# Its own vimp-server on -Server (127.0.0.1:7799 by default, so a server someone else runs on 7788 is left alone).
#
#   powershell -ExecutionPolicy Bypass -File tools\autotest.ps1 [-Move lead] [-JumpMode 5] [-Minutes 12] [-Extra 'VIMP_X=1;...']
param(
    [string]$Move = 'blend',
    [string]$JumpMode = '5',
    [int]$Minutes = 12,
    [string]$Profile = 'Larp 1',
    [int]$ShotEverySec = 20,
    [string]$Label = '',
    [string]$Extra = '',  # more settings: 'VIMP_FORCE_GAIT=0;VIMP_MAX_RATE=1.4'
    [switch]$Vista,       # top view: a fixed camera above, ~6 frames/s with time and part, GIF and paths
    [string]$Server = '127.0.0.1:7799'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent  # the checkout this script is in (C:\Projects\ViMP-sync or any other)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  // A key press as the game reads it (scan code), to the window in front.
  public static void Tap(byte vk) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0x0008, UIntPtr.Zero); System.Threading.Thread.Sleep(120);
    keybd_event(vk, sc, 0x0008 | 0x0002, UIntPtr.Zero);
  }
}
'@

$lock = 'C:\Projects\VIctory-runs\JUEGO-EN-USO.txt'
$stamp = Get-Date -Format yyyyMMdd-HHmmss
$out = "$repo\runs\autotest\$stamp-$Move"
New-Item -ItemType Directory -Force $out | Out-Null
function Note($t) { $l = "[$(Get-Date -Format HH:mm:ss)] $t"; $l; Add-Content "$out\autotest.txt" $l }

# One game at a time.
$waited = 0
while ((Test-Path $lock) -or (Test-Path ($lock -replace '\.txt$', '2.txt')) -or (Get-Process larp -ErrorAction SilentlyContinue)) {
    if ($waited -eq 0) { Note 'A game is open or JUEGO-EN-USO exists: waiting.' }
    Start-Sleep 10; $waited += 10
    if ($waited -ge 600) { Note 'Still busy after 10 min: no test.'; exit 2 }
}
"ViMP autotest, thread sincronizacion ($Move) - $(Get-Date -Format s), up to ~15 min" | Set-Content $lock

# Our vimp.asi: another thread may have installed its own. With the lock taken, this checkout's goes in.
$own = "$repo\build\client\Release\vimp.asi"; $inst = 'C:\Projects\VIctory-runs\larp-runtime\mods\vimp.asi'
if ((Test-Path $own) -and ((-not (Test-Path $inst)) -or (Get-FileHash $own).Hash -ne (Get-FileHash $inst).Hash)) {
    # Keep the one that was there, to put it back when the run ends.
    $prev = "$out\vimp.asi.antes"
    if (Test-Path $inst) { Copy-Item $inst $prev -Force }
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

# The profile's environment, as the launcher builds it (InstanceLauncher.BuildEnv + VimpService.EnvFor).
$cfg = Get-Content "$env:LOCALAPPDATA\AmericasLauncher\instances.json" -Raw | ConvertFrom-Json
$p = $cfg.Profiles | Where-Object Name -eq $Profile | Select-Object -First 1
if (-not $p) { Note "No profile '$Profile'"; Remove-Item $lock; exit 2 }
$runner = $p.RunnerFolder; $bin = Join-Path $runner 'bin'; $mods = Join-Path $runner 'mods'
$envs = [ordered]@{
    LARP_DATA_DIR = Join-Path $runner 'data'; LARP_CACHE_DIR = Join-Path $runner 'cache'
    LARP_CONTROLS = $(if ($p.Controls -eq 'mnk') { 'mnk' } else { 'pad' }); LARP_PROMPTS = $(if ($p.Controls -eq 'mnk') { 'keys' } else { 'xbox' })
    LARP_RESOLUTION = $p.Resolution; LARP_FRAME_RATE = $p.FrameRate; LARP_UPSCALER = $p.Upscaler
    LARP_TEXTURE_DETAIL = $p.TextureDetail; LARP_FIRST_PERSON = $(if ($p.FirstPerson) { 'on' } else { 'off' }); NO_COLOR = '1'
}
if ($p.Upscaler -ne 'off') { $envs.LARP_UPSCALER_SCALE = $p.UpscalerMode }
if ($p.FrameGeneration -and $p.FrameGeneration -ne 'off') { $envs.LARP_FRAME_GENERATION = $p.FrameGeneration; $envs.LARP_FRAME_GENERATOR = $p.FrameGenerator }
$dlss = $p.DlssFolder
if (-not $dlss -and (Test-Path "$bin\dlss")) { $dlss = "$bin\dlss" }
$sl = 'C:\Projects\VIctory-Raptor\nvidia-sdk\Streamline\bin\x64'
if (-not $dlss -and ($p.Upscaler -eq 'dlss' -or ($p.FrameGeneration -ne 'off' -and $p.FrameGenerator -eq 'dlss')) -and (Test-Path $sl)) { $dlss = $sl }
if ($dlss) { $envs.LARP_DLSS_PATH = $dlss }
if (Test-Path "$bin\fsr") { $envs.LARP_FSR_PATH = "$bin\fsr" }
if (Test-Path "$bin\shader-replace") { $envs.LARP_SHADER_REPLACE = "$bin\shader-replace" }
if ($p.Controls -eq 'mnk' -and (Test-Path "$runner\controls.ini")) { $envs.LARP_CONTROLS_INI = "$runner\controls.ini" }
foreach ($line in ("$($p.ExtraEnv)" -split "`n")) { $t = $line.Trim(); $i = $t.IndexOf('='); if ($i -gt 0 -and -not $t.StartsWith('#')) { $envs[$t.Substring(0, $i).Trim()] = $t.Substring($i + 1).Trim() } }
$vlog = "vimp-autotest-$stamp.log"
$envs.VIMP_SERVER = $Server; $envs.VIMP_NAME = $Profile; $envs.VIMP_LOG = $vlog
$envs.VIMP_DEV = '1'; $envs.VIMP_AUTOTEST = '1'; $envs.VIMP_MOVE = $Move; $envs.VIMP_JUMP_MODE = $JumpMode; $envs.VIMP_MIRROR = '1'
if ($Vista) {
    # Light, to capture fast; the top camera and the route in the 40 x 40 m square (vista=1 in vimp.asi).
    $envs.VIMP_VISTA = '1'; $envs.LARP_RESOLUTION = '1920x1080'; $envs.LARP_FRAME_RATE = '60'; $envs.LARP_FRAME_GENERATION = 'off'
}
foreach ($kv in ($Extra -split ';')) { $i = $kv.IndexOf('='); if ($i -gt 0) { $envs[$kv.Substring(0, $i).Trim()] = $kv.Substring($i + 1).Trim() } }
$envs.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content "$out\entorno.txt"

Remove-Item (Join-Path $mods 'vimp-tramo.txt') -ErrorAction SilentlyContinue  # a stale one would caption the first frames
$psi = New-Object System.Diagnostics.ProcessStartInfo 'cmd.exe', "/d /c `"`"$bin\larp.exe`" run `"$($cfg.GameExe)`" --console series-$(if ($p.Console -eq 's') { 's' } else { 'x' }) --execute > `"$out\larp.log`" 2>&1`""
$psi.UseShellExecute = $false; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = $bin
foreach ($k in @($psi.EnvironmentVariables.Keys)) { if ($k -like 'LARP_*' -or $k -like 'VIMP_*') { $psi.EnvironmentVariables.Remove($k) } }
foreach ($e in $envs.GetEnumerator()) { $psi.EnvironmentVariables[$e.Key] = "$($e.Value)" }
$cmd = [System.Diagnostics.Process]::Start($psi)
Note "Larp open ($Profile, move=$Move, jump_mode=$JumpMode, server $Server). Log: $mods\$vlog"

function Game { Get-Process larp -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
function Shot($name) {
    $g = Game; if (-not $g) { return }
    $r = New-Object W+RECT; [W]::GetWindowRect($g.MainWindowHandle, [ref]$r) | Out-Null
    $w = $r.R - $r.L; $h = $r.B - $r.T; if ($w -lt 100 -or $h -lt 100) { return }
    $bmp = New-Object System.Drawing.Bitmap $w, $h
    $gr = [System.Drawing.Graphics]::FromImage($bmp); $gr.CopyFromScreen($r.L, $r.T, 0, 0, $bmp.Size)
    $bmp.Save("$out\$name.png", [System.Drawing.Imaging.ImageFormat]::Png); $gr.Dispose(); $bmp.Dispose()
}
# Top view: a small frame (1280 px) in JPEG, captioned with the time and the part (vimp.asi writes vimp-tramo.txt).
$script:fr = 0; $script:skipped = 0
$jpg = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object MimeType -eq 'image/jpeg'
$jp = New-Object System.Drawing.Imaging.EncoderParameters 1
$jp.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter ([System.Drawing.Imaging.Encoder]::Quality), 80L
$font = New-Object System.Drawing.Font 'Consolas', 16, ([System.Drawing.FontStyle]::Bold)
function ShotFast {
    $g = Game; if (-not $g) { return }
    # The screen copy takes whatever is on top: with another window in front (a chat app popping up) the frame
    # would show that window. Bring the game back, and skip the frame if it is still covered.
    $fpid = 0; [W]::GetWindowThreadProcessId([W]::GetForegroundWindow(), [ref]$fpid) | Out-Null
    if ($fpid -ne $g.Id -and -not (Front)) { $script:skipped++; return }
    $r = New-Object W+RECT; [W]::GetWindowRect($g.MainWindowHandle, [ref]$r) | Out-Null
    $w = $r.R - $r.L; $h = $r.B - $r.T; if ($w -lt 100 -or $h -lt 100) { return }
    $big = New-Object System.Drawing.Bitmap $w, $h
    $gb = [System.Drawing.Graphics]::FromImage($big); $gb.CopyFromScreen($r.L, $r.T, 0, 0, $big.Size)
    $sw = 1280; $sh = [int]($h * 1280 / $w)
    $sm = New-Object System.Drawing.Bitmap $sw, $sh
    $gs = [System.Drawing.Graphics]::FromImage($sm); $gs.DrawImage($big, 0, 0, $sw, $sh)
    $tramo = ''; try { $tramo = (Get-Content "$mods\vimp-tramo.txt" -Raw -ErrorAction Stop).Trim() } catch {}
    $txt = "{0:HH:mm:ss.f}  {1}" -f (Get-Date), $tramo
    $gs.FillRectangle([System.Drawing.Brushes]::Black, 0, $sh - 30, $sw, 30)
    $gs.DrawString($txt, $font, [System.Drawing.Brushes]::Yellow, 6, $sh - 28)
    $script:fr++
    $sm.Save(("$out\vista-{0:D4}.jpg" -f $script:fr), $jpg, $jp)
    $gs.Dispose(); $gb.Dispose(); $sm.Dispose(); $big.Dispose()
    Add-Content "$out\vista-cuadros.csv" ("{0},{1:HH:mm:ss.fff},{2},{3},{4},{5},{6}" -f $script:fr, (Get-Date), $r.L, $r.T, $w, $h, $tramo)
}
function Front {
    $g = Game; if (-not $g) { return $false }
    # Windows does not hand the focus over while another app holds it: a lone Alt first lets it.
    [W]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [W]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
    [W]::ShowWindow($g.MainWindowHandle, 9) | Out-Null; [W]::SetForegroundWindow($g.MainWindowHandle) | Out-Null
    $fpid = 0; [W]::GetWindowThreadProcessId([W]::GetForegroundWindow(), [ref]$fpid) | Out-Null
    return $fpid -eq $g.Id
}

$lastKey = Get-Date; $keys = 0
$deadline = (Get-Date).AddMinutes($Minutes); $lastShot = Get-Date '2000-01-01'; $n = 0; $done = $false; $fronted = $false
$started = $false
while ((Get-Date) -lt $deadline) {
    if ($Vista -and $started) {
        $t0 = Get-Date
        while (((Get-Date) - $t0).TotalSeconds -lt 2) { ShotFast; Start-Sleep -Milliseconds 40 }
    } else { Start-Sleep 2 }
    $log = "$mods\$vlog"
    $text = if (Test-Path $log) { Get-Content $log -Raw } else { '' }
    if ($text -match 'autotest: (the mirror is here|ready)' -and -not $fronted) { $fronted = Front; Note "Game in front: $fronted" }
    # Until vimp.asi starts (in the world): the start screen wants Space (PLAYER) and maybe Enter.
    if (-not ($text -match 'autotest: (the mirror is here|ready)|mirror: a copy|created in') -and (Game) -and ((Get-Date) - $lastKey).TotalSeconds -ge 8) {
        if (Front) { $keys++; $k = if ($keys % 3 -eq 0) { 0x0D } else { 0x20 }; [W]::Tap($k); Note ("Key {0} on the start screen" -f $(if ($k -eq 0x0D) { 'Enter' } else { 'Space' })) }
        $lastKey = Get-Date
        if ($keys % 3 -eq 1) { $n++; Shot ('carga-{0:D2}' -f $n) }
    }
    if ($text -match 'autotest: start' -and ((Get-Date) - $lastShot).TotalSeconds -ge $ShotEverySec) { $n++; Shot ('captura-{0:D2}' -f $n); $lastShot = Get-Date }
    if ($text -match 'autotest: start') { $started = $true }
    if ($text -match 'autotest: done') { $done = $true; break }
    if ($cmd.HasExited -and -not (Get-Process larp -ErrorAction SilentlyContinue)) { Note 'The game closed by itself.'; break }
}
Shot 'captura-final'
Note $(if ($done) { 'Test done.' } else { 'Not done in time.' })

# Close the game and let go of the lock.
Get-Process larp -ErrorAction SilentlyContinue | Stop-Process -Force
try { if (-not $cmd.HasExited) { $cmd.Kill() } } catch {}
Start-Sleep 2
if ((Test-Path "$out\vimp.asi.antes") -and -not (Get-Process larp -ErrorAction SilentlyContinue)) {
    Copy-Item "$out\vimp.asi.antes" $inst -Force; Note 'the vimp.asi that was there is back in mods'
}
if ($script:ownServer) { Stop-Process -Id $script:ownServer.Id -Force -ErrorAction SilentlyContinue }
Remove-Item $lock -ErrorAction SilentlyContinue
Copy-Item "$mods\$vlog" "$out\vimp.log" -ErrorAction SilentlyContinue
Get-ChildItem $mods -Filter 'vimp-rec-*.csv' | Where-Object LastWriteTime -gt (Get-Date).AddMinutes(-$Minutes - 2) | Copy-Item -Destination $out
$base = [IO.Path]::GetFileNameWithoutExtension($vlog)
foreach ($x in 'pista.csv', 'cajanegra.log') { Copy-Item "$mods\$base-$x" "$out\$x" -ErrorAction SilentlyContinue }
if ($Vista) { Note "Frames skipped because another window covered the game: $script:skipped" }
if ($Vista -and (Test-Path "$out\pista.csv")) { python "$repo\tools\vista.py" $out | ForEach-Object { Note $_ } }
$sum = if (Test-Path "$out\vimp.log") { Select-String -Path "$out\vimp.log" -Pattern 'autotest:|population:|vehicle [0-9]|car command|tags: calibrated|jump test|placed|error|fail' | ForEach-Object Line } else { @('no vimp log') }
$sum | Set-Content "$out\resumen.txt"
Note "Results in $out"
$sum | Select-String 'autotest:'

# History across runs (to see regressions): one line per run.
$hist = "$repo\runs\autotest\historial.csv"
if (-not (Test-Path $hist)) { 'fecha,modo,etiqueta,desvio_prom_m,desvio_max_m,a_lo_largo_m,colocada' | Set-Content $hist }
$doneLine = $sum | Where-Object { $_ -match 'autotest: done' } | Select-Object -First 1
if ($doneLine -match 'off avg ([0-9.]+) m, max ([0-9.]+) m, along the motion ([-+0-9.]+) m, placed (\d+)') {
    "$stamp,$Move,$Label,$($Matches[1]),$($Matches[2]),$($Matches[3]),$($Matches[4])" | Add-Content $hist
}
