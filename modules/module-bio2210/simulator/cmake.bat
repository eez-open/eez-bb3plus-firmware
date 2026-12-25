@echo off
rem 64-bit build, same as the BB3+ simulator.
rem Build with: cmake --build build\win64 --config Debug
if not exist "build" mkdir "build"
if not exist "build\win64" mkdir "build\win64"

cd build\win64

cmake ..\.. -A x64

cd ..\..
