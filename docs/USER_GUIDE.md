# TaskNotes — User Guide

End-user manual for configuring and running **TaskNotes** (`v1.5.0`) on Windows 10 and Windows 11.

---

## 1. Launching & System Tray

Run `.\run_latest.bat` (or `build\v1.5.0\TaskNotes.exe` directly):
- Launches the **Homescreen Tasks Notes** card cleanly at the top-right of your primary monitor, complete with a slim icon-only **Right Quick-Access Sidebar** adjacent to the scrollbar (**New Task** — toggles a collapsible bottom multi-line task input right inside the widget that auto-hides on submit/`Esc`/blur, **New Note**, **Switch to/from Scratchpad**, and **Clear Scratchpad** in Scratchpad mode) with hover tooltips. Both the Desktop Widget and Dashboard Tasks tab support multi-line tasks (**`Shift+Enter`** inserts a new line inside the same task; **`Enter`** or **`✓`** submits).
- Adds a compact **TaskNotes** icon to your Windows System Tray:
  - **Left-Click**: Opens the **Tasks, Notes & Settings Dashboard**.
  - **Right-Click**: Quick access to **Open Tasks Dashboard**, **Open Scratchpad**, **Open Notes (Notepad)**, **Settings...**, **Show Homescreen Widget**, **Lock Widget Position**, **Reset Widget Position**, and **Exit TaskNotes**.
- Closing the Dashboard (`×`) automatically saves any pending Notepad edits and hides the Dashboard while keeping the Homescreen Widget and System Tray icon running.

---

## 2. Temporary Scratchpad (`Scratchpad`)

A dedicated pageless writing tab for quick, disposable text that is **never saved permanently**:
- **Pageless Canvas**: Click **`Scratchpad`** in the Dashboard sidebar, **Open Scratchpad** from the System Tray, or the **Scratchpad toggle icon** in the Desktop Widget's Right Quick-Access Sidebar to switch the widget itself between **Tasks** and an inline **Scratchpad** canvas (synced live in memory with the Dashboard). No pages, titles, or files are created.
- **In-Memory Only**: Content stays in RAM while switching tabs or hiding the Dashboard (`×`) to the System Tray, and is discarded automatically when you **Exit TaskNotes** or click **`Clear`**. Nothing is written to disk or the Windows Registry.
- **Shared Editor Preferences**: Automatically follows your **Notepad Word Wrap**, **Editor Font**, **Font Size**, and **Windows 11 Theme** settings, with multi-level Undo/Redo (`Ctrl+Z`/`Ctrl+Y`) and live `Ln / Col / words / chars` stats.

---

## 3. Multi-Page Notepad & Unified Sidebar (`Notes`)

Pages are merged directly into the left Application Sidebar (accessible from any tab):
- **Create & Retrieve Pages**: Click the inline **`+`** button next to **`Notes`** (`Ctrl+N`), or click the **New Note** icon in the Desktop Homescreen Widget's Right Quick-Access Sidebar, to create a page; click any page card in the unified sidebar to open it immediately.
- **Search Pages**: Type in **`Search pages...`** (`Ctrl+F`) to filter across titles, previews, and full page bodies (`Esc` to clear, `Enter` to open top match).
- **Live Markdown Formatting & Shortcuts**: Notes Pages format Markdown visually as you type — scaled bold headings (`#`, `##`, `###` and Setext `===`/`---`), `**bold**`, `*italic*`, `~~strikethrough~~`, monospace `` `inline code` `` and fenced ` ``` ` code blocks, `[links](url)`, `> blockquotes`, bullet/numbered lists, and `- [ ]` / `- [x]` checklists — while saving clean, lossless UTF-8 text to disk (toggleable to Plain Text in Settings). Shortcuts: **`Ctrl+B`** (Bold), **`Ctrl+I`** (Italic), **`Ctrl+E`** (Inline Code), **`Ctrl+Shift+X`** (Strikethrough), **`Ctrl+1`/`2`/`3`** (H1–H3 heading toggle).
- **Auto-Scraped Title from Primary Heading (`# H1`)**: New pages start with an empty **`Page title...`** placeholder; writing a Primary Heading (`# My Title`) automatically scrapes and syncs it as the page title until you manually type an explicit custom title (clearing the Title box re-enables auto-scraping).
- **Minimalist Text Page Header**: Only the **Title input field** and **Star (`★`)** pin toggle appear above the Notepad canvas; Word Wrap, Font Family, Font Size, Auto-Save, and Markdown Formatting are configured under **Settings**.
- **Save Workflow**: Edits auto-save after **1.5 seconds** of inactivity (toggleable to Manual Only in Settings), on **`Ctrl+S`**, on page/tab switch, and on hide or exit.
- **Safe Delete & Undo**: Hover any page in the sidebar and click **`×`** to move it to `.trash\`, with a one-click **Page deleted — Undo** restore banner.

---

## 4. Dashboard → Settings Reference

Open the Dashboard and select **Settings** in the bottom-left sidebar (scroll with the mouse wheel to view all 12 cards):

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
| **Notepad Markdown** | `Formatted` \| `Plain Text` | `Formatted` |

---

## 5. Storage & Registry Reference

- **Preferences**: Stored as `REG_DWORD` values under `HKCU\Software\TaskNotes` (`WidgetEnabled`, `WidgetTheme`, `WidgetLocked`, `WidgetTopmost`, `WidgetOpacityPct`, `WidgetSize`, `WidgetShowCompleted`, `WidgetPosX`, `WidgetPosY`, `DashboardTab`, `DashboardX`, `DashboardY`, `DashboardWidth`, `DashboardHeight`, `ActiveNotePageId`, `NotesWordWrap`, `NotesAutoSave`, `NotesMonospace`, `NotesFontSizePt`, `NotesSidebarCollapsed`, `NotesMarkdown`).
- **Tasks File**: Saved as escaped UTF-8 TSV at `%LOCALAPPDATA%\TaskNotes\todos.tsv` (automatically migrated from `%LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv` on first run if present).
- **Notes Pages**: Saved as atomic UTF-8 plain-text files (`page_000001.txt`, …) with a fast `index.tsv` manifest under `%LOCALAPPDATA%\TaskNotes\notes\` (soft-deleted pages stored in `.trash\`).
- **Startup**: `TaskNotes` never writes to `CurrentVersion\Run`. To start at Windows sign-in, place a shortcut to `run_latest.bat` (or `TaskNotes.exe`) inside `shell:startup`.
