param(
    [switch]$DebugBuild,
    [switch]$RunTests,
    [switch]$SkipGui,
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $repoRoot
try {
    if ([string]::IsNullOrWhiteSpace($OutDir)) {
        $pkgFile = Join-Path $repoRoot "package.json"
        if (Test-Path $pkgFile) {
            $pkgVer = (Get-Content $pkgFile -Raw | ConvertFrom-Json).version
            $OutDir = Join-Path "build" ("v" + $pkgVer)
        } else {
            $OutDir = "build"
        }
    }

    $buildDir = $OutDir
    $objDir   = Join-Path $buildDir "obj"
    New-Item -ItemType Directory -Force -Path $objDir | Out-Null

    $optFlags = if ($DebugBuild) { @("-g", "-O0") } else { @("-O2", "-DNDEBUG") }
    $commonFlags = @(
        "-std=c++17",
        "-Wall", "-Wextra", "-Wpedantic",
        "-DUNICODE", "-D_UNICODE", "-DWIN32_LEAN_AND_MEAN", "-DNOMINMAX",
        "-Iinclude", "-Iresources"
    ) + $optFlags

    $coreSources = @(
        "src/app/AppController.cpp",
        "src/config/ConfigManager.cpp",
        "src/notes/MarkdownParser.cpp",
        "src/notes/NotesStore.cpp",
        "src/schedule/DailyScheduler.cpp",
        "src/todo/TodoStore.cpp",
        "src/ui/DesktopNotesWidget.cpp",
        "src/ui/DailyScheduleView.cpp",
        "src/ui/NotesEditorControl.cpp",
        "src/ui/NotesWorkspaceView.cpp",
        "src/ui/ScratchpadView.cpp",
        "src/ui/DashboardWindow.cpp",
        "src/ui/ScrollHelper.cpp"
    )

    $winLibs   = @("-ldwmapi", "-luser32", "-lgdi32", "-ladvapi32", "-lshell32")
    $linkFlags = @("-static-libgcc", "-static-libstdc++")
    $rcDefines = if ($DebugBuild) { @("-D", "_DEBUG") } else { @("-D", "NDEBUG") }

    if (-not $SkipGui) {
        Write-Host "[1/3] Compiling Win32 resources..."
        $resObj = Join-Path $objDir "TaskNotes.res.o"
        & windres -Iresources @rcDefines resources/TaskNotes.rc -O coff -o $resObj
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

        Write-Host "[2/3] Building TaskNotes.exe..."
        $appExe = Join-Path $buildDir "TaskNotes.exe"
        & g++ @commonFlags -municode -mwindows src/main.cpp @coreSources $resObj -o $appExe @linkFlags @winLibs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        Write-Host "Built: $appExe"
    }

    if ($RunTests) {
        Write-Host "[3/3] Building and running unit tests..."
        $testExe = Join-Path $buildDir "tasknotes_tests.exe"
        & g++ @commonFlags tests/test_main.cpp tests/test_todo.cpp tests/test_daily_scheduler.cpp tests/test_daily_view.cpp tests/test_markdown.cpp tests/test_notes_store.cpp tests/test_notes_view.cpp tests/test_scratchpad_view.cpp tests/test_scroll.cpp tests/test_config.cpp tests/test_desktop_notes.cpp tests/test_dashboard.cpp tests/test_app.cpp @coreSources -o $testExe @linkFlags @winLibs
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        & $testExe
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
} finally {
    Pop-Location
}
