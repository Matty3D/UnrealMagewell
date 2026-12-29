@echo off
setlocal
rem Run in a Visual Studio x64 Developer Command Prompt. Only a scratch project is used.
set "UE=%ProgramFiles%\Epic Games\UE_5.8"
if not "%~1"=="" set "UE=%~1"
set "EDITOR=%UE%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
if not exist "%EDITOR%" (
    echo Pass the Unreal Engine root as the first argument.
    exit /b 1
)
where cl >nul 2>&1 || (
    echo Open a Visual Studio x64 Developer Command Prompt first.
    exit /b 1
)
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "TEST=%ROOT%\Build\Test-%RANDOM%-%RANDOM%"
if exist "%TEST%" exit /b 1
mkdir "%TEST%\Content" || exit /b 1
pushd "%TEST%" || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 "%ROOT%\Tests\ConvertTests.cpp" /Fe:ConvertTests.exe || goto :fail
ConvertTests.exe || goto :fail
cl /nologo /std:c++17 /EHsc /O2 /MT /W4 "%ROOT%\Tests\DirectShowTests.cpp" /Fe:DirectShowTests.exe /link ole32.lib oleaut32.lib strmiids.lib uuid.lib user32.lib hid.lib cfgmgr32.lib || goto :fail
DirectShowTests.exe || goto :fail
xcopy "%ROOT%\Tests\HostProject\*" "%TEST%\" /E /I /Q /Y || goto :fail
xcopy "%ROOT%\Plugin\MagewellDirect\*" "%TEST%\Plugins\MagewellDirect\" /E /I /Q /Y || goto :fail
call "%UE%\Engine\Build\BatchFiles\Build.bat" UnrealEditor Win64 Development "-Project=%TEST%\HostProject.uproject" -WaitMutex -NoHotReload -MaxParallelActions=2 -NoPCH -NoSharedPCH -DisableUnity || goto :fail
set "DEVICE="
if /I "%~2"=="-MagewellNoDevice" set "DEVICE=-MagewellNoDevice"
"%EDITOR%" "%TEST%\HostProject.uproject" /Engine/Maps/Entry -dx12 -sm6 -RenderOffscreen -Unattended -NoSplash -NoSound -NoP4 -NoLiveCoding -NoAutoSave -MagewellValidation %DEVICE% "-ExecCmds=Automation RunTests Magewell.Validation.MediaPlate" "-TestExit=Automation Test Queue Empty" "-ReportExportPath=%TEST%\Report" || goto :fail
findstr /C:"Result={Success} Name={MediaPlate}" "%TEST%\Saved\Logs\HostProject.log" >nul || goto :fail
echo Passed. Results in "%TEST%\Report" and screenshots in "%TEST%\Saved"
popd
exit /b 0
:fail
echo Validation failed. Check "%TEST%" for logs.
popd
exit /b 1
