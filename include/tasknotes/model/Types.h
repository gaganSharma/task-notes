#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"

#include <cstdint>

namespace tasknotes::model {

enum class SystemTheme : uint32_t {
    Dark  = 0,
    Light = 1
};

enum class DashboardTab : uint32_t {
    Tasks      = 0,
    Settings   = 1, // Preserved as 1 for HKCU Registry backwards compatibility
    Notes      = 2,
    Scratchpad = 3,
    Daily      = 4
};

enum class WidgetThemeMode : uint32_t {
    Auto  = 0, // Syncs with Windows 11 system theme
    Dark  = 1,
    Light = 2
};

enum class WidgetSizePreset : uint32_t {
    Compact = 0, // 260 x 300 @ 96 DPI
    Medium  = 1, // 300 x 380 @ 96 DPI
    Large   = 2  // 360 x 480 @ 96 DPI
};

// Persistent user settings stored under HKCU\Software\TaskNotes
struct UserConfiguration {
    bool             widgetEnabled       = true;
    WidgetThemeMode  widgetTheme         = WidgetThemeMode::Auto;
    bool             widgetLocked        = true;
    bool             widgetTopmost       = false; // false = Desktop Homescreen layer
    uint8_t          widgetOpacityPct    = constants::kDefaultOpacityPct;
    WidgetSizePreset widgetSize          = WidgetSizePreset::Medium;
    bool             widgetShowCompleted = false; // false = Pending Only
    int              widgetPosX          = constants::kUnsetWindowCoord;
    int              widgetPosY          = constants::kUnsetWindowCoord;

    DashboardTab dashboardTab    = DashboardTab::Tasks;
    int          dashboardX      = constants::kUnsetWindowCoord;
    int          dashboardY      = constants::kUnsetWindowCoord;
    int          dashboardWidth  = constants::kDefaultDashboardWidth;
    int          dashboardHeight = constants::kDefaultDashboardHeight;

    uint32_t activeNotePageId      = 0;
    bool     notesWordWrap         = true;
    bool     notesAutoSave         = true;
    bool     notesMonospace        = false;
    uint8_t  notesFontSizePt       = constants::kDefaultNotesFontPt;
    bool     notesSidebarCollapsed = false;
    bool     notesMarkdown         = true;
};

} // namespace tasknotes::model
