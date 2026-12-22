@echo off
setlocal
set "UE=%ProgramFiles%\Epic Games\UE_5.8"
if not "%~1"=="" set "UE=%~1"
set "UAT=%UE%\Engine\Build\BatchFiles\RunUAT.bat"
set "SOURCE=%~dp0Plugin\MagewellDirect\MagewellDirect.uplugin"
set "OUTPUT=%~dp0Build\MagewellDirect"
if not exist "%UAT%" (
    echo Could not find "%UAT%". Pass the engine root as the first argument.
    exit /b 1
)
if not exist "%SOURCE%" (
    echo Missing plugin descriptor "%SOURCE%".
    exit /b 1
)
rem BuildPlugin cleans its destination. Always choose a new directory.
if exist "%OUTPUT%" set "OUTPUT=%~dp0Build\Rebuild-%RANDOM%-%RANDOM%\MagewellDirect"
if exist "%OUTPUT%" exit /b 1
call "%UAT%" BuildPlugin -Plugin="%SOURCE%" -Package="%OUTPUT%" -TargetPlatforms=Win64 -Rocket -StrictIncludes
if errorlevel 1 exit /b 1
if not exist "%OUTPUT%\Binaries\Win64\UnrealEditor-MagewellDirect.dll" exit /b 1
if not exist "%OUTPUT%\Binaries\Win64\UnrealEditor-MagewellDirectEditor.dll" exit /b 1
copy /Y "%~dp0LICENSE" "%OUTPUT%\LICENSE" >nul || exit /b 1
echo Built "%OUTPUT%"
echo With Unreal closed, copy this entire MagewellDirect folder into your project's Plugins folder.
exit /b 0
