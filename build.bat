@echo off
rem build.bat - compiles the engine and the tests on Windows with MinGW g++ (MSYS2).
rem If zlib is missing, remove "-lz" and add "-DSTACKATLAS_NO_ZLIB" (then extract .gz files first).
g++ -std=c++17 -O2 -pthread programs\stackatlas.cpp -o stackatlas.exe -lz || exit /b 1
for %%t in (tests\test_*.cpp) do (
    g++ -std=c++17 -O2 -pthread %%t -o %%~nt.exe -lz || exit /b 1
)
echo Built stackatlas.exe and the test programs
