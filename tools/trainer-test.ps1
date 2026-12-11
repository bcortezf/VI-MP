# In-game test of the vimp-trainer resource and of resource pages (NUI): a server of its own with the trainer (world
# changes allowed to everyone), the game on a Larp profile (RT, no DLSS, no frame generation), then the menu by keys:
# open it (F1), make a car and drive it, teleport, set the time and the weather for the server, close it. Screenshots of
# the game's window (the page window is over it) go to the output folder.
#
# Honours the JUEGO-EN-USO.txt lock (VIMP_LOCK, else C:\Projects\VIctory-runs\JUEGO-EN-USO.txt) and puts back the
# vimp.asi and vimp.ini that were in mods.
#
#   powershell -ExecutionPolicy Bypass -File tools\trainer-test.ps1 [-Port 7789] [-Profile 'Larp 1'] [-Out folder] [-GameExe path]
#
# The game is the launcher's GameExe; when that file is gone, the folder that C:\Projects\GTA6.lnk points at.
param(
    [int]$Port = 7789,
    [string]$Profile = 'Larp 1',
    [string]$Name = 'Trainer',
    [string]$Out = '',
    [string]$Who = 'trainer-test',
    [string]$GameExe = ''
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class T {
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
  [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint c, uint t);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int dx, int dy, uint d, UIntPtr e);
  public static void Tap(byte vk) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(70);
    keybd_event(vk, sc, 0x0002, UIntPtr.Zero); System.Threading.Thread.Sleep(120);
  }
  public static void TapScan(byte vk) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0x0008, UIntPtr.Zero); System.Threading.Thread.Sleep(120);
    keybd_event(vk, sc, 0x0008 | 0x0002, UIntPtr.Zero);
  }
  public static void Hold(byte vk, int ms) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0x0008, UIntPtr.Zero); System.Threading.Thread.Sleep(ms);
    keybd_event(vk, sc, 0x0008 | 0x0002, UIntPtr.Zero);
  }
  public static void Turn(int dx, int steps) {
    for (int i = 0; i < steps; i++) { mouse_event(0x0001, dx, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(15); }
  }
}
'@
[T]::SetProcessDPIAware() | Out-Null

$root = Split-Path $PSScriptRoot -Parent
$lock = if ($env:VIMP_LOCK) { $env:VIMP_LOCK } else { 'C:\Projects\VIctory-runs\JUEGO-EN-USO.txt' }
$stamp = Get-Date -Format yyyyMMdd-HHmmss
if (-not $Out) { $Out = "C:\Projects\VIctory-runs\trainer-$stamp" }
New-Item -ItemType Directory -Force $Out | Out-Null
function Note($t) { $l = "[$(Get-Date -Format HH:mm:ss)] $t"; $l; Add-Content "$Out\test.txt" $l -Encoding UTF8 }

$waited = 0
while ((Test-Path $lock) -or (Test-Path ($lock -replace '\.txt$', '2.txt')) -or (Get-Process larp -ErrorAction SilentlyContinue)) {
    if ($waited -eq 0) { Note 'A game is open or the lock is taken: waiting.' }
    Start-Sleep 15; $waited += 15
    if ($waited -ge 2400) { Note 'Still busy after 40 min: not testing.'; exit 2 }
}
"$Who - started $(Get-Date -Format s), up to ~15 min" | Set-Content $lock
Note 'Lock taken.'

$cfg = Get-Content "$env:LOCALAPPDATA\AmericasLauncher\instances.json" -Raw | ConvertFrom-Json
$p = $cfg.Profiles | Where-Object Name -eq $Profile | Select-Object -First 1
if (-not $GameExe) { $GameExe = $cfg.GameExe }
if (-not (Test-Path $GameExe)) {
    $lnk = 'C:\Projects\GTA6.lnk'
    if (Test-Path $lnk) { $GameExe = Join-Path (New-Object -ComObject WScript.Shell).CreateShortcut($lnk).TargetPath (Split-Path $GameExe -Leaf) }
}
if (-not (Test-Path $GameExe)) { Note "No game at $GameExe."; Remove-Item $lock -Force; exit 1 }
Note "Game: $GameExe"
$runner = $p.RunnerFolder; $bin = Join-Path $runner 'bin'; $mods = Join-Path $runner 'mods'
$inst = "$mods\vimp.asi"; $ini = "$mods\vimp.ini"; $hadIni = Test-Path $ini
Copy-Item $inst "$Out\vimp.asi.before" -Force
if ($hadIni) { Copy-Item $ini "$Out\vimp.ini.before" -Force }
Copy-Item "$root\build\client\Release\vimp.asi" $inst -Force
Note ("Test vimp.asi installed (" + (Get-FileHash $inst).Hash.Substring(0, 12) + "); the previous one is in $Out\vimp.asi.before")

$procs = @()
try {
    @"
set sv_hostname "VI:MP trainer test"
add_ace builtin.everyone vimp.trainer.world allow
ensure vimp-trainer
"@ | Set-Content "$Out\server.cfg" -Encoding ASCII
    $procs += Start-Process "$root\target\release\vimp-server.exe" -PassThru -WindowStyle Hidden `
        -ArgumentList '--bind', "127.0.0.1:$Port", '--cfg', "`"$Out\server.cfg`"", '--resources', "`"$root\testdata\example\resources`"" `
        -RedirectStandardOutput "$Out\server.txt" -RedirectStandardError "$Out\server-err.txt"

    $envs = [ordered]@{
        LARP_DATA_DIR = Join-Path $runner 'data'; LARP_CACHE_DIR = Join-Path $runner 'cache'
        LARP_CONTROLS = $(if ($p.Controls -eq 'mnk') { 'mnk' } else { 'pad' }); LARP_PROMPTS = $(if ($p.Controls -eq 'mnk') { 'keys' } else { 'xbox' })
        LARP_RESOLUTION = $p.Resolution; LARP_FRAME_RATE = $p.FrameRate; LARP_UPSCALER = 'off'
        LARP_TEXTURE_DETAIL = $p.TextureDetail; LARP_FIRST_PERSON = 'off'; NO_COLOR = '1'
    }
    if (Test-Path "$bin\shader-replace") { $envs.LARP_SHADER_REPLACE = "$bin\shader-replace" }
    if ($p.Controls -eq 'mnk' -and (Test-Path "$runner\controls.ini")) { $envs.LARP_CONTROLS_INI = "$runner\controls.ini" }
    $vlog = "vimp-trainer-$stamp.log"
    $envs.VIMP_SERVER = "127.0.0.1:$Port"; $envs.VIMP_NAME = $Name; $envs.VIMP_LOG = $vlog; $envs.VIMP_DEBUG = '0'
    $envs.VIMP_NUI_HOST = "$root\target\release\vimp.exe"
    $envs.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content "$Out\env.txt"
    $psi = New-Object System.Diagnostics.ProcessStartInfo 'cmd.exe', "/d /c `"`"$bin\larp.exe`" run `"$GameExe`" --console series-x --execute > `"$Out\larp.log`" 2>&1`""
    $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = $bin
    foreach ($k in @($psi.EnvironmentVariables.Keys)) { if ($k -like 'LARP_*' -or $k -like 'VIMP_*') { $psi.EnvironmentVariables.Remove($k) } }
    foreach ($e in $envs.GetEnumerator()) { $psi.EnvironmentVariables[$e.Key] = "$($e.Value)" }
    $cmd = [System.Diagnostics.Process]::Start($psi)
    Note "Larp started ($Profile, no DLSS/FG, $($p.Resolution))."

    function Game { Get-Process larp -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
    function Locked {
        $fpid = 0; [T]::GetWindowThreadProcessId([T]::GetForegroundWindow(), [ref]$fpid) | Out-Null
        $fp = Get-Process -Id $fpid -ErrorAction SilentlyContinue
        return ($fp -and $fp.ProcessName -eq 'LockApp')
    }
    function Fg {
        $fpid = 0; [T]::GetWindowThreadProcessId([T]::GetForegroundWindow(), [ref]$fpid) | Out-Null
        $fp = Get-Process -Id $fpid -ErrorAction SilentlyContinue
        if ($fp) { $fp.ProcessName } else { '?' }
    }
    function Shot($name) {
        $g = Game; if (-not $g) { return }
        $r = New-Object T+RECT; [T]::GetClientRect($g.MainWindowHandle, [ref]$r) | Out-Null
        $pt = New-Object T+POINT; [T]::ClientToScreen($g.MainWindowHandle, [ref]$pt) | Out-Null
        $w = $r.R - $r.L; $h = $r.B - $r.T; if ($w -lt 100 -or $h -lt 100) { return }
        $bmp = New-Object System.Drawing.Bitmap $w, $h
        $gr = [System.Drawing.Graphics]::FromImage($bmp); $gr.CopyFromScreen($pt.X, $pt.Y, 0, 0, $bmp.Size)
        $bmp.Save("$Out\$name.png", [System.Drawing.Imaging.ImageFormat]::Png); $gr.Dispose(); $bmp.Dispose()
        Note "Screenshot $name ($w x $h, foreground: $(Fg))"
    }
    function Front {
        $g = Game; if (-not $g) { return $false }
        [T]::ShowWindow($g.MainWindowHandle, 9) | Out-Null
        [T]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [T]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
        [T]::SetForegroundWindow($g.MainWindowHandle) | Out-Null
        $fpid = 0; [T]::GetWindowThreadProcessId([T]::GetForegroundWindow(), [ref]$fpid) | Out-Null
        return $fpid -eq $g.Id
    }
    function LogHas($pattern) { (Test-Path "$mods\$vlog") -and (Select-String "$mods\$vlog" -Pattern $pattern -Quiet) }
    # Keys to the menu: only while the page window (vimp.exe) holds the foreground, so none lands elsewhere.
    function Menu([byte[]]$vks) {
        foreach ($vk in $vks) {
            if ((Fg) -ne 'vimp') { Note "The menu does not hold the keyboard (foreground: $(Fg)): key 0x$('{0:X2}' -f $vk) not sent."; return $false }
            [T]::Tap($vk)
        }
        return $true
    }
    function Open {
        Front | Out-Null; Start-Sleep 1
        [T]::Tap(0x70)   # F1
        for ($k = 0; $k -lt 10 -and (Fg) -ne 'vimp'; $k++) { Start-Sleep -Milliseconds 300 }
        Start-Sleep 1
        if ((Fg) -ne 'vimp') { Note "F1 did not give the menu the keyboard (foreground: $(Fg))."; return $false }
        return $true
    }
    $DOWN = 0x28; $UP = 0x26; $ENTER = 0x0D; $ESC = 0x1B; $BACK = 0x08; $RIGHT = 0x27

    $deadline = (Get-Date).AddMinutes(8); $keys = 0; $lastKey = Get-Date; $inWorld = $false
    while ((Get-Date) -lt $deadline) {
        Start-Sleep 2
        if (Locked) { Note 'Windows is locked: stopping.'; break }
        if (LogHas 'tags: cam rot') { $inWorld = $true; break }
        if ($cmd.HasExited -and -not (Get-Process larp -ErrorAction SilentlyContinue)) { Note 'The game closed by itself.'; break }
        if ((Game) -and ((Get-Date) - $lastKey).TotalSeconds -ge 8) {
            if (Front) { $keys++; [T]::TapScan($(if ($keys % 3 -eq 0) { 0x0D } else { 0x20 })) }
            $lastKey = Get-Date
        }
    }
    if (-not $inWorld) { Note 'Did not reach the world.'; return }
    Note 'In the world.'
    Front | Out-Null; Start-Sleep 2
    [T]::Hold(0x57, 1500); Start-Sleep 6
    Front | Out-Null; [T]::Turn(2, 1); Start-Sleep 1
    Shot 'trainer-00-world'
    Note ('Page window: ' + $(if (LogHas 'nui: the page window connected') { 'connected' } else { 'NOT connected' }))

    # 1. Open: the main page.
    if (Open) {
        Shot 'trainer-01-main'
        # 2. Vehicles > first category > first car.
        Menu @($DOWN, $ENTER) | Out-Null; Start-Sleep 1
        Shot 'trainer-02-vehicles'
        Menu @($ENTER) | Out-Null; Start-Sleep 1
        Shot 'trainer-03-cars'
        Menu @($ENTER) | Out-Null
        for ($k = 0; $k -lt 20 -and -not (LogHas 'script car \d+: .* (made|refused)|is no vehicle model'); $k++) { Start-Sleep 1 }
        Start-Sleep 2
        Shot 'trainer-04-car-made'
        Menu @($ESC) | Out-Null; Start-Sleep 2
        Front | Out-Null; [T]::Turn(2, 1); Start-Sleep 2
        Shot 'trainer-05-driving'
    }
    # 3. World: Noon and Heavy rain, then Sunset (19:30), for the whole server.
    if (Open) {
        Menu @($DOWN, $DOWN, $DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 1
        Shot 'trainer-09-world'
        Menu @($DOWN, $DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 2   # Noon
        Menu @($DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 3   # Heavy rain
        Shot 'trainer-10-rain-set'
        Menu @($ESC) | Out-Null; Start-Sleep 15
        Front | Out-Null; Start-Sleep 2
        Shot 'trainer-11-rain'
        Start-Sleep 15
        Shot 'trainer-12-rain-later'
    }
    if (Open) {
        Menu @($DOWN, $DOWN, $DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 1
        Menu @($DOWN, $DOWN, $DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 3
        Shot 'trainer-13-sunset'
        Menu @($ESC) | Out-Null; Start-Sleep 3
    }
    # 4. Teleport > Places > Jason's house (indoors: the player goes on foot, the car stays).
    if (Open) {
        Menu @($DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 1
        Shot 'trainer-06-teleport'
        Menu @($DOWN, $DOWN, $ENTER) | Out-Null; Start-Sleep 5
        Shot 'trainer-07-teleported'
        Menu @($ESC) | Out-Null; Start-Sleep 3
        Front | Out-Null; [T]::Turn(2, 1); Start-Sleep 2
        Shot 'trainer-08-after-teleport'
    }
    # 5. Player > Heal and God mode; then close with F1.
    if (Open) {
        Menu @($ENTER) | Out-Null; Start-Sleep 1
        Menu @($ENTER, $DOWN, $ENTER) | Out-Null; Start-Sleep 1
        Shot 'trainer-14-player'
        Menu @(0x70) | Out-Null; Start-Sleep 2
        Shot 'trainer-15-closed'
    }
    Select-String "$mods\$vlog" -Pattern 'nui:|script car|vimp-trainer|SCRIPT ERROR|scripts: ' | Select-Object -Last 40 | ForEach-Object { Note $_.Line }
} finally {
    Get-Process larp -ErrorAction SilentlyContinue | Stop-Process -Force
    foreach ($pr in $procs) { try { if (-not $pr.HasExited) { $pr.Kill() } } catch {} }
    # The page window ends with the game; make sure (only ours: started from this tree).
    Get-Process vimp -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq "$root\target\release\vimp.exe" } | Stop-Process -Force
    Start-Sleep 3
    Copy-Item "$Out\vimp.asi.before" $inst -Force
    if ($hadIni) { Copy-Item "$Out\vimp.ini.before" $ini -Force } else { Remove-Item $ini -ErrorAction SilentlyContinue }
    Note ("Previous vimp.asi restored (" + (Get-FileHash $inst).Hash.Substring(0, 12) + ")")
    Copy-Item "$mods\$vlog" "$Out\vimp.log" -ErrorAction SilentlyContinue
    Remove-Item $lock -ErrorAction SilentlyContinue
    Note "Lock released. Results in $Out"
}
