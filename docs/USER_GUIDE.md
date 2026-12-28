# TaskNotes — User Guide

End-user manual for configuring and running **TaskNotes** (`v1.1.2`) on Windows 10 and Windows 11.

---

## 1. Launching & System Tray

Run `.\run_latest.bat` (or `build\v1.1.2\TaskNotes.exe` directly):
- Launches the **Homescreen Tasks Notes** card cleanly at the top-right of your primary monitor (with a bottom **`New Note +`** button to create and open a new Notepad page directly).
- Adds a compact **TaskNotes** icon to your Windows System Tray:
  - **Left-Click**: Opens the **Tasks, Notes & Settings Dashboard**.
  - **Right-Click**: Quick access to **Open Tasks Dashboard**, **Open Notes (Notepad)**, **Settings...**, **Show Homescreen Widget**, **Lock Widget Position**, **Reset Widget Position**, and **Exit TaskNotes**.
- Closing the Dashboard (`×`) automatically saves any pending Notepad edits and hides the Dashboard while keeping the Homescreen Widget and System Tray icon running.

---

## 2. Multi-Page Notepad (`Notes` Tab)

Select **Notes** in the Dashboard sidebar (or right-click the Tray icon → **Open Notes (Notepad)**):
- **Create & Retrieve Pages**: Click **`+ New Page`** (`Ctrl+N`) to create a page; click any page card in the left Pages list to retrieve and edit it immediately.
- **Search Pages**: Type in **`Search pages...`** (`Ctrl+F`) to filter across titles, previews, and full page bodies (press `Esc` to clear, `Enter` to open top match).
- **Save Workflow**: Edits auto-save after **1.5 seconds** of inactivity (toggleable to Manual Only in Settings), on **`Ctrl+S`** / **Save** button, on page/tab switch, and on hide or exit.
- **Pin, Wrap & Distraction-Free Mode**: Pin favorite pages to the top (`★`), toggle line wrapping (`Wrap` / `Raw`), or collapse the Pages pane (`☰` / `Ctrl+\`).
- **Safe Delete & Undo**: Deleted pages move to `.trash\` with a one-click **Page deleted — Undo** restore banner.

---

## 3. Dashboard → Settings Reference

Open the Dashboard and select **Settings** in the bottom-left sidebar (scroll with the mouse wheel to view all 11 cards):

| Setting Card | Options | Default |
| :--- | :--- | :--- |
| **Homescreen Tasks Widget** | `On (Permanent)` \| `Off` | `On` |
| **Windows 11 Theme** | `Auto (Win 11)` \| `Dark` \| `Light` | `Auto (Win 11)` |
| **Position & Drag Lock** | `Locked (Static)` \| `Unlocked (Drag)` \| `Reset Pos` | `Locked (Static)` |
| **Window Layer Behavior** | `Desktop (Homescreen)` \| `Always on Top` | `Desktop (Homescreen)` |
| **Widget Opacity** | `75%` \| `85%` \| `95%` \| `100%` | `95%` |
| **Widget Size** | `Compact` (`260×300`) \| `Medium` (`300×380`) \| `Large` (`360×480`) | `Medium` |
| **Displayed Tasks** | `Pending Only` \| `Show Completed` | `Pending Only` |
| **Notepad Auto-Save** | `Auto-Save (1.5s)` \| `Manual (Ctrl+S)` | `Auto-Save (1.5s)` |
| **Notepad Word Wrap** | `Wrap Lines` \| `No Wrap` | `Wrap Lines` |
| **Notepad Editor Font** | `Segoe UI` \| `Monospace` | `Segoe UI` |
| **Notepad Font Size** | `Small (9pt)` \| `Medium (10pt)` \| `Large (12pt)` | `Medium (10pt)` |

---

## 4. Storage & Registry Reference

- **Preferences**: Stored as `REG_DWORD` values under `HKCU\Software\TaskNotes` (`WidgetEnabled`, `WidgetTheme`, `WidgetLocked`, `WidgetTopmost`, `WidgetOpacityPct`, `WidgetSize`, `WidgetShowCompleted`, `WidgetPosX`, `WidgetPosY`, `DashboardTab`, `DashboardX`, `DashboardY`, `DashboardWidth`, `DashboardHeight`, `ActiveNotePageId`, `NotesWordWrap`, `NotesAutoSave`, `NotesMonospace`, `NotesFontSizePt`, `NotesSidebarCollapsed`).
- **Tasks File**: Saved as escaped UTF-8 TSV at `%LOCALAPPDATA%\TaskNotes\todos.tsv` (automatically migrated from `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` on first run if present).
- **Notes Pages**: Saved as atomic UTF-8 plain-text files (`page_000001.txt`, …) with a fast `index.tsv` manifest under `%LOCALAPPDATA%\TaskNotes\notes\` (soft-deleted pages stored in `.trash\`).
- **Startup**: `TaskNotes` never writes to `CurrentVersion\Run`. To start at Windows sign-in, place a shortcut to `run_latest.bat` (or `TaskNotes.exe`) inside `shell:startup`.
