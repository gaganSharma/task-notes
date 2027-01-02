#pragma once

// Application version (auto-synced from package.json by scripts/build_release.ps1)
#define VER_MAJOR 1
#define VER_MINOR 6
#define VER_PATCH 1
#define VER_BUILD 0

#define VER_FILEVERSION        VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_PRODUCTVERSION     VER_MAJOR,VER_MINOR,VER_PATCH,VER_BUILD
#define VER_FILEVERSION_STR    "1.6.1.0"
#define VER_PRODUCTVERSION_STR "1.6.1.0"

// Shared Windows VersionInfo metadata
#define VER_COMPANYNAME_STR    "Gagan Sharma"
#define VER_PRODUCTNAME_STR    "TaskNotes"
#define VER_LEGALCOPYRIGHT_STR "Copyright (C) 2026 Gagan Sharma"
#define VER_COMMENTS_STR       "Zero-dependency native C++17 Win32 Windows 11 Homescreen Tasks & Notes widget"

// Application icon resource ID (lowest ID ensures Explorer uses it as the .exe icon)
#define IDI_APP_ICON 101

// Tray context menu command IDs
#define IDM_OPEN_DASHBOARD   2000
#define IDM_OPEN_SETTINGS    2001
#define IDM_TOGGLE_WIDGET    2002
#define IDM_TOGGLE_LOCK      2003
#define IDM_RESET_WIDGET_POS 2004
#define IDM_OPEN_NOTES       2005
#define IDM_OPEN_SCRATCHPAD  2006
#define IDM_OPEN_DAILY       2007
#define IDM_EXIT             2099
