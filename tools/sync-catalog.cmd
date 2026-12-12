@echo off
REM Copy Kerosene model name lists for ViMP tooling (vehicles/peds). Requires clone at ..\Kerosene.
set SRC=%~dp0..\Kerosene\data
set DST=%~dp0
if not exist "%SRC%\vehicles.txt" (
  echo Clone Kerosene first: git clone https://github.com/ACDevkit/Kerosene ..\Kerosene
  exit /b 1
)
copy /Y "%SRC%\vehicles.txt" "%DST%natives_catalog_vehicles_kerosene.txt" >nul
copy /Y "%SRC%\peds.txt" "%DST%natives_catalog_peds_kerosene.txt" >nul
echo Wrote natives_catalog_*_kerosene.txt beside this script.