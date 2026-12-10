@echo off
rem tools\build.cmd <ViceHook folder>: builds vimp-server, vimp-bot and vimp.asi.
setlocal
set "ROOT=%~dp0.."
set "VH=%~1"
if "%VH%"=="" set "VH=C:\vicehook"
pushd "%ROOT%" || exit /b 1
cargo build --release || goto :fail
cargo test --release -q || goto :fail
cmake -S client -B build\client -A x64 -DVICEHOOK_DIR="%VH%" || goto :fail
cmake --build build\client --config Release || goto :fail
echo.
echo Built: target\release\vimp-server.exe, target\release\vimp-bot.exe, build\client\Release\vimp.asi
popd
exit /b 0
:fail
echo BUILD FAILED
popd
exit /b 1
