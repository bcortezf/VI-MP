# In-game test of the VI:MP interface: opens a Larp profile (RT, no DLSS, no frame generation) against a server of its
# own on port 7799 with three showcase bots (health, weapon, aiming and chat lines), brings the camera behind the player,
# types a chat line with T and takes screenshots with the ViceHook overlay. Honours the JUEGO-EN-USO.txt lock and puts
# back the vimp.asi that was in mods.
#
# -Scene settings instead opens the settings menu (F2), changes the debug panel there, then changes vimp.ini through the
# launcher's Settings while the game runs. mods\vimp.ini is put back afterwards too.
#
# -Scene voice: the game talks a test tone 3 s of every 5 (dev=1, voice_test_tone=1) and a voice_test player talks to
# everyone, so the voice chip (TALKING, HEARD BY), the talking players and the tags show without a person; then the
# F2 menu's microphone rows (level, hear yourself, test sound) and the launcher's microphone test.
#
#   powershell -ExecutionPolicy Bypass -File tools\ui-test.ps1 [-Minutes 3] [-Say "hello everyone"] [-Scene chat|settings]
param(
    [int]$Minutes = 3,
    [string]$Profile = 'Larp 1',
    [string]$Name = 'Player',
    [string]$Say = 'hello everyone, heading to the port',
    [string]$Extra = '',
    [ValidateSet('chat', 'settings', 'voice')][string]$Scene = 'chat',
    [double]$Ahead = 4.5,
    [string]$Who = 'ui-test'
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class U {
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
    keybd_event(vk, sc, 0x0008, UIntPtr.Zero); System.Threading.Thread.Sleep(120);
    keybd_event(vk, sc, 0x0008 | 0x0002, UIntPtr.Zero);
  }
  // By virtual key (what the ViceHook keyboard handler and GetAsyncKeyState read), with the scan code too.
  public static void TapVk(byte vk) {
    byte sc = (byte)MapVirtualKey(vk, 0);
    keybd_event(vk, sc, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(70);
    keybd_event(vk, sc, 0x0002, UIntPtr.Zero); System.Threading.Thread.Sleep(50);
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
[U]::SetProcessDPIAware() | Out-Null

$root = Split-Path $PSScriptRoot -Parent
$lock = if ($env:VIMP_LOCK) { $env:VIMP_LOCK } else { "$root\runs\JUEGO-EN-USO.txt" }
$stamp = Get-Date -Format yyyyMMdd-HHmmss
$out = "$root\runs\ui\$stamp"
New-Item -ItemType Directory -Force $out | Out-Null
function Note($t) { $l = "[$(Get-Date -Format HH:mm:ss)] $t"; $l; Add-Content "$out\test.txt" $l -Encoding UTF8 }

# One game at a time: wait for the lock (up to 40 min) and take it.
$waited = 0
while ((Test-Path $lock) -or (Test-Path ($lock -replace '\.txt$', '2.txt')) -or (Get-Process larp -ErrorAction SilentlyContinue)) {
    if ($waited -eq 0) { Note 'A game is open or JUEGO-EN-USO is taken: waiting.' }
    Start-Sleep 15; $waited += 15
    if ($waited -ge 2400) { Note 'Still busy after 40 min: not testing.'; exit 2 }
}
"VI:MP UI test ($Scene, $Who) - started $(Get-Date -Format s), up to ~15 min" | Set-Content $lock
Note 'Lock taken.'

$cfg = Get-Content "$env:LOCALAPPDATA\AmericasLauncher\instances.json" -Raw | ConvertFrom-Json
$p = $cfg.Profiles | Where-Object Name -eq $Profile | Select-Object -First 1
$runner = $p.RunnerFolder; $bin = Join-Path $runner 'bin'; $mods = Join-Path $runner 'mods'
$inst = "$mods\vimp.asi"; $mine = "$root\build\client\Release\vimp.asi"
Copy-Item $inst "$out\vimp.asi.before" -Force
$ini = "$mods\vimp.ini"; $hadIni = Test-Path $ini
if ($hadIni) { Copy-Item $ini "$out\vimp.ini.before" -Force }
Copy-Item $mine $inst -Force
Note ("Test vimp.asi installed (" + (Get-FileHash $inst).Hash.Substring(0, 12) + "); the previous one is in $out\vimp.asi.before")

$procs = @()
try {
    $srv = Start-Process "$root\target\release\vimp-server.exe" -ArgumentList '--bind', '127.0.0.1:7799' -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput "$out\server.txt" -RedirectStandardError "$out\server-err.txt"
    $procs += $srv
    function StartBots($center) {
        # Accents as code points: Windows PowerShell reads a script without a BOM as ANSI.
        $i = [char]0xED
        $a = @('--server', '127.0.0.1:7799', '--count', '3', '--names', "Luc${i}a,Mateo,Sof${i}a",'--showcase', '--wander', '--radius', '2.5')
        if ($center) { $a += @('--center', $center) }
        $script:procs += Start-Process "$root\target\release\vimp-bot.exe" -ArgumentList $a `
            -PassThru -WindowStyle Hidden -RedirectStandardOutput "$out\bots.txt" -RedirectStandardError "$out\bots-err.txt"
        Note "Bots started (center: $(if ($center) { $center } else { 'next to the player' }))"
    }

    # RT without DLSS or frame generation (test rule), the rest as the profile.
    $envs = [ordered]@{
        LARP_DATA_DIR = Join-Path $runner 'data'; LARP_CACHE_DIR = Join-Path $runner 'cache'
        LARP_CONTROLS = $(if ($p.Controls -eq 'mnk') { 'mnk' } else { 'pad' }); LARP_PROMPTS = $(if ($p.Controls -eq 'mnk') { 'keys' } else { 'xbox' })
        LARP_RESOLUTION = $p.Resolution; LARP_FRAME_RATE = $p.FrameRate; LARP_UPSCALER = 'off'
        LARP_TEXTURE_DETAIL = $p.TextureDetail; LARP_FIRST_PERSON = 'off'; NO_COLOR = '1'
    }
    if (Test-Path "$bin\shader-replace") { $envs.LARP_SHADER_REPLACE = "$bin\shader-replace" }
    if ($p.Controls -eq 'mnk' -and (Test-Path "$runner\controls.ini")) { $envs.LARP_CONTROLS_INI = "$runner\controls.ini" }
    $vlog = "vimp-ui-$stamp.log"
    $envs.VIMP_SERVER = '127.0.0.1:7799'; $envs.VIMP_NAME = $Name; $envs.VIMP_LOG = $vlog; $envs.VIMP_DEBUG = '0'
    foreach ($kv in ($Extra -split ';')) { $i = $kv.IndexOf('='); if ($i -gt 0) { $envs[$kv.Substring(0, $i).Trim()] = $kv.Substring($i + 1).Trim() } }
    $envs.GetEnumerator() | ForEach-Object { "$($_.Key)=$($_.Value)" } | Set-Content "$out\env.txt"

    $psi = New-Object System.Diagnostics.ProcessStartInfo 'cmd.exe', "/d /c `"`"$bin\larp.exe`" run `"$($cfg.GameExe)`" --console series-x --execute > `"$out\larp.log`" 2>&1`""
    $psi.UseShellExecute = $false; $psi.CreateNoWindow = $true; $psi.WorkingDirectory = $bin
    foreach ($k in @($psi.EnvironmentVariables.Keys)) { if ($k -like 'LARP_*' -or $k -like 'VIMP_*') { $psi.EnvironmentVariables.Remove($k) } }
    foreach ($e in $envs.GetEnumerator()) { $psi.EnvironmentVariables[$e.Key] = "$($e.Value)" }
    $cmd = [System.Diagnostics.Process]::Start($psi)
    Note "Larp started ($Profile, no DLSS/FG, $($p.Resolution))."

    function Game { Get-Process larp -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 }
    function Locked {
        $fpid = 0; [U]::GetWindowThreadProcessId([U]::GetForegroundWindow(), [ref]$fpid) | Out-Null
        $fp = Get-Process -Id $fpid -ErrorAction SilentlyContinue
        return ($fp -and $fp.ProcessName -eq 'LockApp')
    }
    function Shot($name) {
        $g = Game; if (-not $g) { return }
        $r = New-Object U+RECT; [U]::GetClientRect($g.MainWindowHandle, [ref]$r) | Out-Null
        $pt = New-Object U+POINT; [U]::ClientToScreen($g.MainWindowHandle, [ref]$pt) | Out-Null
        $w = $r.R - $r.L; $h = $r.B - $r.T; if ($w -lt 100 -or $h -lt 100) { return }
        $bmp = New-Object System.Drawing.Bitmap $w, $h
        $gr = [System.Drawing.Graphics]::FromImage($bmp); $gr.CopyFromScreen($pt.X, $pt.Y, 0, 0, $bmp.Size)
        $bmp.Save("$out\$name.png", [System.Drawing.Imaging.ImageFormat]::Png); $gr.Dispose(); $bmp.Dispose()
        Note "Screenshot $name ($w x $h)"
    }
    function Front {
        $g = Game; if (-not $g) { return $false }
        [U]::ShowWindow($g.MainWindowHandle, 9) | Out-Null
        # A background process cannot bring a window to the front; after an Alt tap, Windows lets it.
        [U]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [U]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
        [U]::SetForegroundWindow($g.MainWindowHandle) | Out-Null
        $fpid = 0; [U]::GetWindowThreadProcessId([U]::GetForegroundWindow(), [ref]$fpid) | Out-Null
        return $fpid -eq $g.Id
    }
    function TypeText($s) {
        foreach ($ch in $s.ToUpperInvariant().ToCharArray()) {
            if ($ch -eq ' ') { [U]::TapVk(0x20) }
            elseif ($ch -eq ',') { [U]::TapVk(0xBC) }
            elseif (($ch -ge 'A' -and $ch -le 'Z') -or ($ch -ge '0' -and $ch -le '9')) { [U]::TapVk([byte][char]$ch) }
        }
    }

    # Into the world: Space and sometimes Enter on the title screen, until ViMP logs the camera.
    $deadline = (Get-Date).AddMinutes(8); $keys = 0; $lastKey = Get-Date; $inWorld = $false; $n = 0
    while ((Get-Date) -lt $deadline) {
        Start-Sleep 2
        if (Locked) { Note 'Windows is locked: no screenshots or input possible, stopping.'; break }
        $text = if (Test-Path "$mods\$vlog") { Get-Content "$mods\$vlog" -Raw } else { '' }
        if ($text -match 'tags: cam rot') { $inWorld = $true; break }
        if ($cmd.HasExited -and -not (Get-Process larp -ErrorAction SilentlyContinue)) { Note 'The game closed by itself.'; break }
        if ((Game) -and ((Get-Date) - $lastKey).TotalSeconds -ge 8) {
            if (Front) { $keys++; [U]::Tap($(if ($keys % 3 -eq 0) { 0x0D } else { 0x20 })) } else { Note 'Could not bring the game to the front.' }
            $lastKey = Get-Date
            if ($keys % 4 -eq 1) { $n++; Shot ('load-{0:D2}' -f $n) }
        }
    }
    if ($inWorld) {
        Note 'In the world.'
        # With nobody playing the game shows a scenic camera: walking a bit with W brings back the one behind the player.
        Front | Out-Null; Start-Sleep 2
        [U]::Hold(0x57, 1500); Start-Sleep 7
        $center = $null; $t0 = Get-Date
        while (-not $center -and ((Get-Date) - $t0).TotalSeconds -lt 30) {
            $m = Select-String "$mods\$vlog" -Pattern 'tags: cam rot .*, cam (\S+) (\S+) (\S+), head (\S+) (\S+) (\S+)' | Select-Object -Last 1
            if ($m) {
                $g = $m.Matches[0].Groups; $c = 1..6 | ForEach-Object { [double]::Parse($g[$_].Value, [Globalization.CultureInfo]::InvariantCulture) }
                $dx = $c[3] - $c[0]; $dy = $c[4] - $c[1]; $len = [Math]::Sqrt($dx * $dx + $dy * $dy)
                if ($len -gt 0.5 -and $len -lt 8) {
                    $inv = [Globalization.CultureInfo]::InvariantCulture
                    $center = '{0},{1},{2}' -f ($c[3] + $dx / $len * $Ahead).ToString('0.0', $inv), ($c[4] + $dy / $len * $Ahead).ToString('0.0', $inv), ($c[5] - 0.6).ToString('0.0', $inv)
                }
            }
            if (-not $center) { Start-Sleep 3 }
        }
        if (-not $center) { Note 'The camera did not get behind the player: bots next to them.' }
        StartBots $center
        Start-Sleep 14   # the bots join and say their first lines
        if ($Scene -eq 'voice') {
            $ta = @('--talk', '127.0.0.1:7799', '300'); if ($center) { $ta += $center }
            $script:procs += Start-Process "$root\build\client\Release\voice_test.exe" -ArgumentList $ta -PassThru -WindowStyle Hidden `
                -RedirectStandardOutput "$out\talker.txt" -RedirectStandardError "$out\talker-err.txt"
            Note 'A voice_test player talks to everyone (two notes).'
            Start-Sleep 4
            for ($k = 1; $k -le 8; $k++) { Front | Out-Null; [U]::Turn(2, 1); Start-Sleep -Milliseconds 1300; Shot ('voice-{0:D2}' -f $k) }
            # The menu: F2, then down to the microphone level (row 14), hear yourself, test the speakers.
            Front | Out-Null; [U]::TapVk(0x71); Start-Sleep 2
            for ($k = 0; $k -lt 13; $k++) { [U]::TapVk(0x28) }
            Start-Sleep 1; Shot 'voice-menu-01-level'
            Start-Sleep 2; Shot 'voice-menu-02-level'
            [U]::TapVk(0x28); [U]::TapVk(0x27); Start-Sleep 1; Shot 'voice-menu-03-hear-yourself'
            [U]::TapVk(0x28); [U]::TapVk(0x0D); Start-Sleep 0.3; Shot 'voice-menu-04-test-sound'
            [U]::TapVk(0x26); [U]::TapVk(0x26); [U]::TapVk(0x26); Start-Sleep 1; Shot 'voice-menu-05-devices'
            [U]::TapVk(0x1B); Start-Sleep 2; Shot 'voice-menu-06-closed'
            # The launcher's microphone test (its own config, pointing at this larp); nothing is saved.
            $cfgDir = "$out\launcher"; New-Item -ItemType Directory -Force $cfgDir | Out-Null
            "[vimp]`r`nlarp=$runner`r`nname=$Name`r`n" | Set-Content "$cfgDir\config.ini" -Encoding ASCII
            $eval = "setTimeout(function(){document.querySelector('[data-view=settings]').click();setTimeout(function(){" +
                "document.querySelector('#a-meter').scrollIntoView({block:'center'});document.querySelector('#a-mic').click();" +
                "document.querySelector('#a-play').click();},1500);},500)"
            $li = New-Object System.Diagnostics.ProcessStartInfo "$root\target\release\vimp.exe"
            $li.UseShellExecute = $false; $li.EnvironmentVariables['VIMP_CONFIG'] = "$cfgDir\config.ini"; $li.EnvironmentVariables['VIMP_UI_EVAL'] = $eval
            $launcher = [System.Diagnostics.Process]::Start($li); $procs += $launcher
            Start-Sleep 6
            $lw = $null; for ($k = 0; $k -lt 10 -and -not $lw; $k++) { $launcher.Refresh(); if ($launcher.MainWindowHandle -ne 0) { $lw = $launcher.MainWindowHandle } else { Start-Sleep 1 } }
            if ($lw) {
                [U]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [U]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero); [U]::SetForegroundWindow($lw) | Out-Null; Start-Sleep 1
                $r = New-Object U+RECT; [U]::GetClientRect($lw, [ref]$r) | Out-Null
                $pt = New-Object U+POINT; [U]::ClientToScreen($lw, [ref]$pt) | Out-Null
                $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
                $gr = [System.Drawing.Graphics]::FromImage($bmp); $gr.CopyFromScreen($pt.X, $pt.Y, 0, 0, $bmp.Size)
                $bmp.Save("$out\voice-launcher.png", [System.Drawing.Imaging.ImageFormat]::Png); $gr.Dispose(); $bmp.Dispose()
                Note 'Screenshot voice-launcher'
            } else { Note 'The launcher window did not show.' }
            try { $launcher.Kill() } catch {}
            Select-String "$mods\$vlog" -Pattern 'voice:|settings:' | Select-Object -Last 30 | ForEach-Object { Note $_.Line }
            return
        }
        if ($Scene -eq 'settings') {
            # The menu: F2 opens it on the first row (debug panel, off in tests); Right turns it on; Esc closes.
            Front | Out-Null; [U]::Turn(2, 1)
            [U]::TapVk(0x71); Start-Sleep 2
            Shot 'settings-01-open'
            [U]::TapVk(0x27); Start-Sleep 2
            Shot 'settings-02-debug-on'
            [U]::TapVk(0x28); [U]::TapVk(0x28); Start-Sleep 1
            Shot 'settings-03-tag-distance'
            [U]::TapVk(0x1B); Start-Sleep 2
            Shot 'settings-04-closed'
            Note ("vimp.ini after the menu: " + ((Select-String $ini -Pattern '^(debug|tags|ui_scale)=' | ForEach-Object Line) -join ', '))

            # The launcher, on a config of its own that points at this larp: its Settings page turns the name tags
            # off and makes the interface bigger, and saves. The running game should follow within a second.
            $cfgDir = "$out\launcher"; New-Item -ItemType Directory -Force $cfgDir | Out-Null
            "[vimp]`r`nlarp=$runner`r`nname=$Name`r`n" | Set-Content "$cfgDir\config.ini" -Encoding ASCII
            $eval = "setTimeout(function(){document.querySelector('[data-view=settings]').click();setTimeout(function(){" +
                "document.querySelector('#g-tags').value='0';document.querySelector('#g-ui_scale').value='1.25';" +
                "document.querySelector('#g-tags').scrollIntoView();" +
                "setTimeout(function(){document.querySelector('#s-save').click();},2500);},800);},500)"
            $li = New-Object System.Diagnostics.ProcessStartInfo "$root\target\release\vimp.exe"
            $li.UseShellExecute = $false; $li.EnvironmentVariables['VIMP_CONFIG'] = "$cfgDir\config.ini"; $li.EnvironmentVariables['VIMP_UI_EVAL'] = $eval
            $launcher = [System.Diagnostics.Process]::Start($li); $procs += $launcher
            Start-Sleep 4
            $lw = $null; for ($k = 0; $k -lt 10 -and -not $lw; $k++) { $launcher.Refresh(); if ($launcher.MainWindowHandle -ne 0) { $lw = $launcher.MainWindowHandle } else { Start-Sleep 1 } }
            if ($lw) {
                $r = New-Object U+RECT; [U]::GetClientRect($lw, [ref]$r) | Out-Null
                $pt = New-Object U+POINT; [U]::ClientToScreen($lw, [ref]$pt) | Out-Null
                $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
                $gr = [System.Drawing.Graphics]::FromImage($bmp); $gr.CopyFromScreen($pt.X, $pt.Y, 0, 0, $bmp.Size)
                $bmp.Save("$out\settings-05-launcher.png", [System.Drawing.Imaging.ImageFormat]::Png); $gr.Dispose(); $bmp.Dispose()
                Note 'Screenshot settings-05-launcher'
            } else { Note 'The launcher window did not show.' }
            Start-Sleep 3
            Note ("vimp.ini after the launcher: " + ((Select-String $ini -Pattern '^(debug|tags|ui_scale)=' | ForEach-Object Line) -join ', '))
            try { $launcher.Kill() } catch {}
            Front | Out-Null; [U]::Turn(2, 1); Start-Sleep 2
            Shot 'settings-06-after-launcher'
            Select-String "$mods\$vlog" -Pattern 'settings:' | ForEach-Object { Note $_.Line }
            return
        }
        Front | Out-Null; [U]::Turn(2, 1); Start-Sleep 2
        Shot 'chat-01-lines'

        # Type a line: T opens the entry, then the letters, a screenshot while typing, Enter sends.
        Front | Out-Null
        [U]::TapVk(0x54); Start-Sleep 1
        TypeText $Say; Start-Sleep 1
        Shot 'chat-02-typing'
        [U]::TapVk(0x0D); Start-Sleep 2
        Shot 'chat-03-sent'
        # Esc cancels without sending.
        [U]::TapVk(0x54); Start-Sleep 1; TypeText 'no se envia'; [U]::TapVk(0x1B); Start-Sleep 1
        Shot 'chat-04-cancelled'

        $end = (Get-Date).AddMinutes($Minutes); $i = 0
        while ((Get-Date) -lt $end) {
            $i++
            if (Locked) { Note 'Windows is locked: stopping.'; break }
            Front | Out-Null
            [U]::Turn(2, 1); Start-Sleep 8   # a touch of the mouse: without it the scenic camera comes back
            Shot ('chat-{0:D2}' -f ($i + 4))
            if ($cmd.HasExited -and -not (Get-Process larp -ErrorAction SilentlyContinue)) { Note 'The game closed by itself.'; break }
        }
    }
} finally {
    Get-Process larp -ErrorAction SilentlyContinue | Stop-Process -Force
    foreach ($pr in $procs) { try { if (-not $pr.HasExited) { $pr.Kill() } } catch {} }
    Start-Sleep 3
    Copy-Item "$out\vimp.asi.before" $inst -Force
    if ($hadIni) { Copy-Item "$out\vimp.ini.before" $ini -Force } else { Remove-Item $ini -ErrorAction SilentlyContinue }
    Note ("Previous vimp.asi restored (" + (Get-FileHash $inst).Hash.Substring(0, 12) + ")")
    Copy-Item "$mods\$vlog" "$out\vimp.log" -ErrorAction SilentlyContinue
    Remove-Item $lock -ErrorAction SilentlyContinue
    Note "Lock released. Results in $out"
}
