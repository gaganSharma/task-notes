@echo off
setlocal

REM Direct MSVC x64 Release build for TaskNotes.
REM Run from a "x64 Native Tools Command Prompt for VS 2022".
REM Automatically reads version from package.json and outputs to build\vX.Y.Z\msvc\.

for /f "usebackq delims=" %%V in (`powershell -NoProfile -Command "(Get-Content package.json -Raw | ConvertFrom-Json).version"`) do set APP_VER=%%V
if "%APP_VER%"=="" set APP_VER=1.0.0
set OUT_DIR=build\v%APP_VER%\msvc

if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

echo [1/2] Compiling Win32 resources (v%APP_VER% manifest + VersionInfo)...
rc /nologo /DNDEBUG /I resources /fo "%OUT_DIR%\TaskNotes.res" resources\TaskNotes.rc
if errorlevel 1 exit /b 1

echo [2/2] Compiling and linking TaskNotes.exe...
cl /nologo /std:c++17 /O2 /MT /EHsc /W4 ^
    /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
    /I include /I resources ^
    /Fo:"%OUT_DIR%\\" ^
    /Fe:"%OUT_DIR%\TaskNotes.exe" ^
    src\main.cpp ^
    src\app\AppController.cpp ^
    src\config\ConfigManager.cpp ^
    src\notes\MarkdownParser.cpp ^
    src\notes\NotesStore.cpp ^
    src\schedule\DailyScheduler.cpp ^
    src\todo\TodoStore.cpp ^
    src\ui\DesktopNotesWidget.cpp ^
    src\ui\DailyScheduleView.cpp ^
    src\ui\NotesEditorControl.cpp ^
    src\ui\NotesWorkspaceView.cpp ^
    src\ui\ScratchpadView.cpp ^
    src\ui\DashboardWindow.cpp ^
    src\ui\ScrollHelper.cpp ^
    "%OUT_DIR%\TaskNotes.res" ^
    /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
    dwmapi.lib user32.lib gdi32.lib advapi32.lib shell32.lib

if errorlevel 1 exit /b 1

echo Build succeeded (v%APP_VER%):
echo   - %OUT_DIR%\TaskNotes.exe
endlocal
