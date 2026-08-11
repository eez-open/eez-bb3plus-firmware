set SDL2DIR=%~dp0..\..\..\..\SDL2-2.0.14
set SDL2IMAGEDIR=%~dp0..\..\..\..\SDL2_image-2.0.4

if not exist "build" mkdir "build"
if not exist "build\win64" mkdir "build\win64"

cd build\win64

cmake ..\.. -A x64

cd ..\..