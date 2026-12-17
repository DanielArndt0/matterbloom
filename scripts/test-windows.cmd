@echo off
setlocal EnableExtensions
cd /d "%~dp0.."
if exist "C:\TDM-GCC-64\bin\g++.exe" set "PATH=C:\TDM-GCC-64\bin;%PATH%"
cmake -S . -B build-headless -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release -DMATTERBLOOM_HEADLESS=ON
if errorlevel 1 exit /b 1
cmake --build build-headless --parallel 4
if errorlevel 1 exit /b 1
ctest --test-dir build-headless --output-on-failure
exit /b %errorlevel%
