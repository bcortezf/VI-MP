# Downloads libopus 1.5.2 (BSD-3-Clause, https://opus-codec.org) into third_party/opus, checked by
# its SHA-256. vimp.asi's voice chat builds it from source (client/CMakeLists.txt, OPUS_DIR).
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root 'third_party\opus'
if (Test-Path (Join-Path $dest 'include\opus.h')) { Write-Host "libopus is already in $dest"; exit 0 }
$url = 'https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz'
$sha = '65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1'
$tmp = Join-Path ([IO.Path]::GetTempPath()) ('opus-' + [guid]::NewGuid())
New-Item -ItemType Directory $tmp | Out-Null
$tgz = Join-Path $tmp 'opus.tar.gz'
Invoke-WebRequest $url -OutFile $tgz
if ((Get-FileHash $tgz -Algorithm SHA256).Hash.ToLower() -ne $sha) { throw "opus-1.5.2.tar.gz: wrong SHA-256" }
tar -xzf $tgz -C $tmp
New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
Move-Item (Join-Path $tmp 'opus-1.5.2') $dest
Remove-Item -Recurse -Force $tmp
Write-Host "libopus 1.5.2 in $dest"
