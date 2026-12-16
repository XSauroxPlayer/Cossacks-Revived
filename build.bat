@echo off
rem Builds ddraw.dll, dplayx.dll, the launcher Cossacks.exe and the test tool deskrun.exe (Visual Studio 2022 with
rem C++ and its CMake) and copies them into game\ (made by tools\build.py).
setlocal
set CMAKE=cmake
where cmake >nul 2>nul || set CMAKE="C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
%CMAKE% -S "%~dp0wrapper" -B "%~dp0wrapper\build" -A Win32 || exit /b 1
%CMAKE% --build "%~dp0wrapper\build" --config Release -- /m /v:minimal || exit /b 1
if exist "%~dp0game\dmcr.exe" (
    copy /y "%~dp0wrapper\build\ddraw\Release\ddraw.dll" "%~dp0game\" >nul
    copy /y "%~dp0wrapper\build\dplayx\Release\dplayx.dll" "%~dp0game\" >nul
    copy /y "%~dp0wrapper\build\launcher\Release\Cossacks.exe" "%~dp0game\" >nul
    if not exist "%~dp0game\CossacksRevived.ini" copy "%~dp0wrapper\CossacksRevived.ini" "%~dp0game\" >nul
    echo Copied ddraw.dll, dplayx.dll and Cossacks.exe into game\
)
