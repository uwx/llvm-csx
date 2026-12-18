@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Insiders\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cmake -S "%~dp0." -B "%~dp0build" -G Ninja -DLLVM_INCLUDE_TESTS=ON -DLLVM_DIR=W:/projects/llvm-cbe/llvm-project/llvm/build/build64/lib/cmake/llvm
if errorlevel 1 exit /b 1
cmake --build "%~dp0build" -j 8
