@echo off
rem tools\test-bots.cmd [count]: a local vimp-server and some bots that walk near the first real player.
setlocal
set "ROOT=%~dp0.."
set "N=%~1"
if "%N%"=="" set "N=3"
start "vimp-server" "%ROOT%\target\release\vimp-server.exe" --bind 127.0.0.1:7788
timeout /t 1 >nul
start "vimp-bot" "%ROOT%\target\release\vimp-bot.exe" --server 127.0.0.1:7788 --count %N% --wander
