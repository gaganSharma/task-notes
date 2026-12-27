# TaskNotes — User Guide

End-user manual for configuring and running **TaskNotes** (`v1.0.0`) on Windows 10 and Windows 11.

---

## 1. Launching & System Tray

Run `.\run_latest.bat` (or `build\v1.0.0\TaskNotes.exe` directly):
- Launches the **Homescreen Tasks Notes** card cleanly at the top-right of your primary monitor.
- Adds a compact **TaskNotes** icon to your Windows System Tray:
  - **Left-Click**: Opens the **Tasks & Settings Dashboard**.
  - **Right-Click**: Quick access to **Open Tasks Dashboard**, **Settings...**, **Show Homescreen Widget**, **Lock Widget Position**, **Reset Widget Position**, and **Exit TaskNotes**.
- Closing the Dashboard (`×`) hides the Dashboard while keeping the Homescreen Widget and System Tray icon running.

---

## 2. Dashboard → Settings Reference

Open the Dashboard and select **Settings** in the bottom-left sidebar (scroll with the mouse wheel to view all 7 cards):

| Setting Card | Options | Default |
| :--- | :--- | :--- |
| **Homescreen Tasks Widget** | `On (Permanent)` \| `Off` | `On` |
| **Windows 11 Theme** | `Auto (Win 11)` \| `Dark` \| `Light` | `Auto (Win 11)` |
| **Position & Drag Lock** | `Locked (Static)` \| `Unlocked (Drag)` \| `Reset Pos` | `Locked (Static)` |
| **Window Layer Behavior** | `Desktop (Homescreen)` \| `Always on Top` | `Desktop (Homescreen)` |
| **Widget Opacity** | `75%` \| `85%` \| `95%` \| `100%` | `95%` |
| **Widget Size** | `Compact` (`260×300`) \| `Medium` (`300×380`) \| `Large` (`360×480`) | `Medium` |
| **Displayed Tasks** | `Pending Only` \| `Show Completed` | `Pending Only` |

---

## 3. Storage & Registry Reference

- **Preferences**: Stored as `REG_DWORD` values under `HKCU\Software\TaskNotes` (`WidgetEnabled`, `WidgetTheme`, `WidgetLocked`, `WidgetTopmost`, `WidgetOpacityPct`, `WidgetSize`, `WidgetShowCompleted`, `WidgetPosX`, `WidgetPosY`, `DashboardTab`, `DashboardX`, `DashboardY`, `DashboardWidth`, `DashboardHeight`).
- **Tasks File**: Saved as escaped UTF-8 TSV at `%LOCALAPPDATA%\TaskNotes\todos.tsv` (automatically migrated from `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` on first run if present).
- **Startup**: `TaskNotes` never writes to `CurrentVersion\Run`. To start at Windows sign-in, place a shortcut to `run_latest.bat` (or `TaskNotes.exe`) inside `shell:startup`.
