if not exist "build" mkdir "build"
if not exist "build\win64" mkdir "build\win64"

cd build\win64

cmake ..\.. -A x64

cd ..\..