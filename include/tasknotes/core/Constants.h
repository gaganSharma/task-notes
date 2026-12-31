#pragma once

#include "tasknotes/core/Platform.h"

#include <cstdint>

namespace tasknotes::constants {

// Application identity & window class names
inline constexpr wchar_t kAppName[]                 = L"TaskNotes";
inline constexpr wchar_t kSentinelWindowClassName[] = L"TaskNotesSentinelWnd";
inline constexpr wchar_t kDesktopNotesClassName[]   = L"TaskNotesDesktopCardWnd";
inline constexpr wchar_t kWidgetTooltipClassName[]  = L"TaskNotesWidgetTooltipWnd";
inline constexpr wchar_t kDashboardClassName[]      = L"TaskNotesDashboardWnd";
inline constexpr wchar_t kMutexName[]               = L"Local\\TaskNotes_SingleInstance";
inline constexpr wchar_t kTaskbarCreatedMsg[]       = L"TaskbarCreated";

// Tray icon callback message
inline constexpr UINT kTrayCallbackMsg = WM_APP + 42;
inline constexpr UINT kTrayIconId      = 1;

// Registry persistence path (HKCU)
inline constexpr wchar_t kConfigRegistryPath[] = L"Software\\TaskNotes";

// Registry value names
inline constexpr wchar_t kRegValWidgetEnabled[]       = L"WidgetEnabled";
inline constexpr wchar_t kRegValWidgetTheme[]         = L"WidgetTheme";
inline constexpr wchar_t kRegValWidgetLocked[]        = L"WidgetLocked";
inline constexpr wchar_t kRegValWidgetTopmost[]       = L"WidgetTopmost";
inline constexpr wchar_t kRegValWidgetOpacityPct[]    = L"WidgetOpacityPct";
inline constexpr wchar_t kRegValWidgetSize[]          = L"WidgetSize";
inline constexpr wchar_t kRegValWidgetShowCompleted[] = L"WidgetShowCompleted";
inline constexpr wchar_t kRegValWidgetPosX[]          = L"WidgetPosX";
inline constexpr wchar_t kRegValWidgetPosY[]          = L"WidgetPosY";
inline constexpr wchar_t kRegValDashboardTab[]        = L"DashboardTab";
inline constexpr wchar_t kRegValDashboardX[]          = L"DashboardX";
inline constexpr wchar_t kRegValDashboardY[]          = L"DashboardY";
inline constexpr wchar_t kRegValDashboardWidth[]      = L"DashboardWidth";
inline constexpr wchar_t kRegValDashboardHeight[]     = L"DashboardHeight";
inline constexpr wchar_t kRegValActiveNotePageId[]    = L"ActiveNotePageId";
inline constexpr wchar_t kRegValNotesWordWrap[]       = L"NotesWordWrap";
inline constexpr wchar_t kRegValNotesAutoSave[]       = L"NotesAutoSave";
inline constexpr wchar_t kRegValNotesMonospace[]      = L"NotesMonospace";
inline constexpr wchar_t kRegValNotesFontSizePt[]        = L"NotesFontSizePt";
inline constexpr wchar_t kRegValNotesSidebarCollapsed[]  = L"NotesSidebarCollapsed";
inline constexpr wchar_t kRegValNotesMarkdown[]          = L"NotesMarkdown";

// Base DPI & geometry (at 96 DPI / 100% scale)
inline constexpr int kBaseDpi                 = 96;
inline constexpr int kDefaultDashboardWidth   = 780;
inline constexpr int kDefaultDashboardHeight  = 540;
inline constexpr int kMinDashboardWidth       = 500;
inline constexpr int kMinDashboardHeight      = 420;
inline constexpr int kMaxDashboardWidth       = 2400;
inline constexpr int kMaxDashboardHeight      = 1600;
inline constexpr int kUnsetWindowCoord        = -2147483647 - 1; // INT32_MIN sentinel

// Notepad editor defaults & timers
inline constexpr uint8_t kMinNotesFontPt       = 8;
inline constexpr uint8_t kMaxNotesFontPt       = 20;
inline constexpr uint8_t kDefaultNotesFontPt   = 10;
inline constexpr UINT    kNotesAutoSaveDelayMs = 1500;

// Desktop Notes Widget presets (at 96 DPI)
inline constexpr int kNotesCompactW = 260;
inline constexpr int kNotesCompactH = 300;
inline constexpr int kNotesMediumW  = 300;
inline constexpr int kNotesMediumH  = 380;
inline constexpr int kNotesLargeW   = 360;
inline constexpr int kNotesLargeH   = 480;
inline constexpr int kNotesEdgeMargin = 24;

inline constexpr uint8_t kMinOpacityPct     = 75;
inline constexpr uint8_t kMaxOpacityPct     = 100;
inline constexpr uint8_t kDefaultOpacityPct = 95;

} // namespace tasknotes::constants
