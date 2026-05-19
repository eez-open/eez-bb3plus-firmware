set SDL2DIR=%~dp0..\..\..\..\SDL2-2.0.14
set SDL2IMAGEDIR=%~dp0..\..\..\..\SDL2_image-2.0.4

if not exist "build" mkdir "build"
if not exist "build\win32" mkdir "build\win32"

cd build\win32

cmake ..\.. -A Win32

cd ..\..