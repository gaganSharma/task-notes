# TaskNotes

![Version](https://img.shields.io/badge/Version-v1.7.0-purple)
![Language](https://img.shields.io/badge/C%2B%2B-17-blue?logo=cplusplus)
![Platform](https://img.shields.io/badge/Platform-Windows%2010%20%2F%2011-0078D6?logo=windows)
![Dependencies](https://img.shields.io/badge/Runtime%20Dependencies-Zero-brightgreen)
![Architecture](https://img.shields.io/badge/Win32-Single--Threaded-informational)

A lightweight, zero-dependency native **C++17 Win32** Windows 11-themed permanent **Desktop Homescreen Tasks & Notes widget** paired with a standalone **Tasks & Settings Dashboard** and System Tray control.

> **Project Origin**: `TaskNotes` was separated out of **NetSpeedTaskbar** (`v1.6.0`) into its own focused repository so network telemetry (`NetSpeedTaskbar v2.0.0+`) and desktop task management (`TaskNotes v1.0.0+`) can evolve independently with clean, single-purpose architectures. On first launch, `TaskNotes` automatically imports any existing tasks from `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` into `%LOCALAPPDATA%\TaskNotes\todos.tsv`.

---

## Features

- **Permanent Windows 11 Homescreen Notes Card** — Borderless native Fluent card (`DWMWA_WINDOW_CORNER_PREFERENCE`, `DWMWA_USE_IMMERSIVE_DARK_MODE`, `DWMWA_BORDER_COLOR`, configurable `LWA_ALPHA` opacity) pinned to the desktop layer via `Progman` ownership + `HWND_BOTTOM` so it stays permanently on your Windows Homescreen behind regular apps and remains visible through **`Win + D` (Show Desktop)**.
- **Static & Lockable Placement** — **Locked (Static)** by default so clicking checkboxes or scrolling never moves it accidentally; unlock in **Dashboard → Settings** (or the System Tray menu) to drag across monitors, with automatic multi-monitor `rcWork` clamping and one-click **Reset Pos**.
- **Wrapped Multi-Line Tasks, Smooth Scroll, Inline Quick-Add & Right Quick-Access Sidebar** — Tasks support explicit multi-line content (**`Shift+Enter`** for next line, **`Enter`** to submit) with Windows 11 accent checkboxes, smooth Precision Touchpad / mouse-wheel scrolling with a draggable Fluent scrollbar, instant live two-way sync with the Tasks Dashboard (`TodoStore`), a collapsible bottom inline **New Task** input that appears on demand and auto-hides on submit/`Esc`/blur, and an icon-only **Right Quick-Access Sidebar** adjacent to the scrollbar (with Fluent hover tooltips) for **New Task**, **New Note**, **Switch Tasks ↔ Scratchpad** (in-place widget Scratchpad synced live in RAM with the Dashboard), and **Clear Scratchpad**.
- **Auto Daily Scheduler & Completion History** — Define recurring daily tasks (including multi-line tasks via `Shift+Enter`) that automatically refresh into your **Tasks** checklist each calendar day — on app launch, at midnight (lightweight 60 s background check), or instantly on wake from sleep (`WM_POWERBROADCAST`) and system clock changes (`WM_TIMECHANGE`) — without creating duplicates. Every linked task displays a subtle **`↻`** recurring badge in both the Desktop Widget and Dashboard, and checking/unchecking it live-syncs its daily **Completed / Uncompleted** record to `%LOCALAPPDATA%\TaskNotes\daily_history.tsv`.
- **Standalone Sidebar Dashboard (`Tasks` + `Daily` + `Scratchpad` + `Notes` Notepad + Scrollable `Settings`)** — Click **`↗`** on the homescreen widget or use the System Tray icon to open the resizable Windows 11 Dashboard:
  - **Tasks Tab**: Variable-height multi-line checklist paired with an auto-growing bottom input box (**`Enter`** or **`✓`** inserts at top, **`Shift+Enter`** inserts a new line in the same task), checkbox-only completion toggling with strikethrough, subtle **`↻`** recurring badge for scheduled daily tasks, hover delete (`×`), and **Clear Done**.
  - **Daily Tab (Auto Daily Scheduler & History)**:
    - **`Scheduled`**: Add, pause/resume (**Active** / **Paused**), delete, or force-refresh (**Refresh Today**) recurring daily tasks with today's status and lifetime `completed/total` ratio badges.
    - **`History`**: Browse daily **Completed** (`✓ Completed`) and **Uncompleted** (`○ Uncompleted`) records by date (`<` / `>` / **`Today`**) with a clickable **7-day consistency strip** and completion percentage summary.
  - **Scratchpad Tab (Temporary Pageless Writing)**: Dedicated distraction-free plain-text canvas with a one-click **Clear** button and live `Ln / Col / words / chars` status bar. Keeps drafts strictly in RAM for the current session (surviving tab switches and hiding to tray) and discards them on exit without ever writing to disk.
  - **Notes Tab (Minimalist Multi-Page Markdown Notepad)**: Unified Application Sidebar houses **`Notes (M)` + inline `+`**, live **`Search pages...`**, and the scrollable Pages list (with pin `★`, hover delete `×`, and soft-trash **Undo Delete**) — click any page from any tab to jump directly into a distraction-free live Markdown editor (`msftedit.dll` with `EDIT` fallback) featuring only the **Title input** (auto-scraped from the `# Primary Heading` when no explicit title is set) and **Star (`★`)** button above the canvas, real-time formatting (`#`–`###`, `**bold**`, `*italic*`, `~~strike~~`, `` `code` ``, fenced blocks, `> quotes`, `[links](url)`, `- [x]` tasks) with shortcuts (`Ctrl+B`/`I`/`E`/`Shift+X`/`1–3`), multi-level Undo/Redo (`Ctrl+Z`/`Ctrl+Y`), hybrid 1.5 s auto-save + `Ctrl+S`, and atomic UTF-8 file-per-page persistence under `%LOCALAPPDATA%\TaskNotes\notes\`.
  - **Settings Tab *(Scrollable)***: Houses every Desktop Tasks Widget & Notepad preference — **On/Off**, **Windows 11 Theme (`Auto` / `Dark` / `Light`)**, **Position (`Locked` / `Unlocked` / `Reset Pos`)**, **Window Layer (`Desktop Homescreen` / `Always on Top`)**, **Opacity (`75%` / `85%` / `95%` / `100%`)**, **Size (`Compact` / `Medium` / `Large`)**, **Displayed Tasks (`Pending Only` / `Show Completed`)**, **Notepad Auto-Save**, **Word Wrap**, **Font Family (`Segoe UI` / `Monospace`)**, **Font Size (`9pt` / `10pt` / `12pt`)**, and **Notepad Markdown (`Formatted` / `Plain Text`)**.
- **Portable & Non-Invasive** — Zero external runtime dependencies (links strictly against `dwmapi`, `user32`, `gdi32`, `advapi32`, `shell32`), `asInvoker` UAC, `PerMonitorV2` DPI, single-instance mutex (`Local\TaskNotes_SingleInstance`), and zero startup Registry hooks.

---

## Quick Start

```powershell
# Versioned SemVer auto-build into build/v1.7.0/ + run unit tests
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -RunTests

# Launch the latest built version listed in package.json
.\run_latest.bat

# Bump SemVer version automatically (patch | minor | major)
powershell -ExecutionPolicy Bypass -File scripts\build_release.ps1 -Bump patch -RunTests
```

---

## Documentation

- **[User Guide & Registry Reference](docs/USER_GUIDE.md)** — Homescreen widget behavior, Dashboard Settings reference, `HKCU\Software\TaskNotes` schema, startup folder setup, and clean uninstall.
