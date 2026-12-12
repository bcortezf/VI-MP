# Fetches and builds ViceHook the way the release does (.github/workflows/release.yml): ACDevkit/vicehook at the
# commit the release pins, with third_party/vicehook-patches applied, targets ViceHook and ViceHookLoader.
#   tools\fetch-vicehook.ps1 [-Dest <folder>]
# The default folder is `vicehook` beside this repo, where a vimp.exe built from the repo looks for ViceHook.dll
# (cli/src/main.rs) and what tools\build.cmd and install.cmd take with that folder as their argument.
# Uses the CMake on PATH, else the one Visual Studio (or its Build Tools) brings.
param([string]$Dest = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path (Split-Path -Parent $root) 'vicehook' }

# The repository and the commit, read from the release workflow so both never differ.
$wf = Get-Content -Raw (Join-Path $root '.github\workflows\release.yml')
$repo = [regex]::Match($wf, 'VICEHOOK_REPO:\s*(\S+)').Groups[1].Value
$commit = [regex]::Match($wf, 'VICEHOOK_COMMIT:\s*([0-9a-f]{40})').Groups[1].Value
if (-not $repo -or -not $commit) { throw 'VICEHOOK_REPO or VICEHOOK_COMMIT not found in release.yml' }

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
  $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
  if (Test-Path $vswhere) {
    foreach ($vs in & $vswhere -all -products '*' -property installationPath) {
      $c = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
      if (Test-Path $c) { $cmake = $c; break }
    }
  }
}
if (-not $cmake) { throw 'no CMake: install it, or Visual Studio Build Tools with "C++ CMake tools"' }

if (Test-Path (Join-Path $Dest 'sdk\inc\main.h')) {
  $have = (git -C $Dest rev-parse HEAD 2>$null)
  if ($have -ne $commit) { throw "$Dest holds ViceHook $have, not ${commit}: move it aside or pass -Dest" }
  Write-Host "ViceHook $commit is already in $Dest"
} else {
  if ((Test-Path $Dest) -and (Get-ChildItem $Dest -Force | Select-Object -First 1)) { throw "$Dest is not empty" }
  git -c init.defaultBranch=main init -q $Dest
  git -C $Dest config core.autocrlf false
  git -C $Dest fetch -q --depth 1 $repo $commit
  if ($LASTEXITCODE) { throw "fetching ${repo} ${commit} failed" }
  git -C $Dest checkout -q FETCH_HEAD
  Get-ChildItem (Join-Path $root 'third_party\vicehook-patches\*.patch') | Sort-Object Name | ForEach-Object {
    git -C $Dest apply --whitespace=nowarn $_.FullName
    if ($LASTEXITCODE) { throw "patch $($_.Name) does not apply" }
  }
  Write-Host "ViceHook $commit in $Dest (patches applied)"
}

& $cmake -S $Dest -B (Join-Path $Dest 'build') -A x64
if ($LASTEXITCODE) { throw 'ViceHook configure failed' }
& $cmake --build (Join-Path $Dest 'build') --config Release --target ViceHook ViceHookLoader
if ($LASTEXITCODE) { throw 'ViceHook build failed' }
Write-Host "Built: $Dest\build\Release\ViceHook.dll"
