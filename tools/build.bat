@echo off
rem Configures and builds one folder inside a Visual Studio environment.
rem %1 = vcvars64.bat   %2 = source folder   %3 = build folder
rem What the configure step is given besides comes from STRATA_CMAKE_ARGS. It runs every time,
rem so a changed setting (another OpenSSL named, say) counts in a folder built before.
rem STRATA_TOOLSET (14.50, say; tools/toolset.mjs finds the newest that makes right programs) names the compiler, where that Visual
rem Studio has it. A build folder belongs to the compiler it was made with.
set TOOLSET=
if not "%STRATA_TOOLSET%"=="" if exist "%~dp1..\..\Tools\MSVC\%STRATA_TOOLSET%*" set TOOLSET=-vcvars_ver=%STRATA_TOOLSET%
call "%~1" %TOOLSET% >nul 2>nul
if errorlevel 1 exit /b 1
cmake -S "%~2" -B "%~3" -G Ninja %STRATA_CMAKE_ARGS%
if errorlevel 1 exit /b 1
rem STRATA_BUILD_ARGS goes to ninja (tools/noticed.mjs: -k 0, every error in one go).
rem The warnings that do not stop a build are kept apart and counted (tools/shown.mjs).
node "%~dp0shown.mjs" "%~3\warnings-shown.txt" cmake --build "%~3" -- %STRATA_BUILD_ARGS%
