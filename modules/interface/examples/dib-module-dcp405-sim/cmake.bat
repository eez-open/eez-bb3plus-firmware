if not exist "build" mkdir "build"
if not exist "build\win32" mkdir "build\win32"

cd build\win32

cmake ..\.. -A Win32

cd ..\..