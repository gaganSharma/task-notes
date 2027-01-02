#include "tasknotes/config/ConfigManager.h"
#include "tasknotes/core/Platform.h"

#include <iostream>
#include <string>

namespace {

int gCfgFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gCfgFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct TempRegistryTreeGuard {
    std::wstring subKey;
    ~TempRegistryTreeGuard() {
        if (!subKey.empty()) {
            RegDeleteTreeW(HKEY_CURRENT_USER, subKey.c_str());
        }
    }
};

} // namespace

int RunConfigTests() {
    using namespace tasknotes::config;
    using namespace tasknotes::model;
    gCfgFailures = 0;

    // Sanitize clamping & enum normalization
    UserConfiguration bad{};
    bad.widgetTheme      = static_cast<WidgetThemeMode>(99);
    bad.widgetSize       = static_cast<WidgetSizePreset>(77);
    bad.dashboardTab     = static_cast<DashboardTab>(55);
    bad.widgetOpacityPct = 20;
    bad.dashboardWidth   = 100;
    bad.dashboardHeight  = 9999;
    bad.widgetPosX       = -1280;
    bad.widgetPosY       = -40;
    bad.notesFontSizePt  = 4;

    const UserConfiguration clean = ConfigManager::Sanitize(bad);
    ExpectTrue(clean.widgetTheme == WidgetThemeMode::Auto, "Config_SanitizeTheme");
    ExpectTrue(clean.widgetSize == WidgetSizePreset::Medium, "Config_SanitizeSize");
    ExpectTrue(clean.dashboardTab == DashboardTab::Tasks, "Config_SanitizeTab");
    ExpectTrue(clean.widgetOpacityPct == tasknotes::constants::kMinOpacityPct,
               "Config_SanitizeMinOpacity");
    ExpectTrue(clean.dashboardWidth == tasknotes::constants::kMinDashboardWidth,
               "Config_SanitizeMinWidth");
    ExpectTrue(clean.dashboardHeight == tasknotes::constants::kMaxDashboardHeight,
               "Config_SanitizeMaxHeight");
    ExpectTrue(clean.notesFontSizePt == tasknotes::constants::kMinNotesFontPt,
               "Config_SanitizeMinNotesFontPt");
    ExpectTrue(clean.widgetPosX == -1280 && clean.widgetPosY == -40,
               "Config_PreservesNegativeCoords");

    UserConfiguration notesTabCfg{};
    notesTabCfg.dashboardTab    = DashboardTab::Notes;
    notesTabCfg.notesFontSizePt = 40;
    const auto cleanNotesCfg    = ConfigManager::Sanitize(notesTabCfg);
    ExpectTrue(cleanNotesCfg.dashboardTab == DashboardTab::Notes,
               "Config_PreservesNotesTab");
    ExpectTrue(cleanNotesCfg.notesFontSizePt == tasknotes::constants::kMaxNotesFontPt,
               "Config_SanitizeMaxNotesFontPt");

    UserConfiguration scratchpadTabCfg{};
    scratchpadTabCfg.dashboardTab = DashboardTab::Scratchpad;
    ExpectTrue(ConfigManager::Sanitize(scratchpadTabCfg).dashboardTab == DashboardTab::Scratchpad,
               "Config_PreservesScratchpadTab");

    UserConfiguration dailyTabCfg{};
    dailyTabCfg.dashboardTab = DashboardTab::Daily;
    ExpectTrue(ConfigManager::Sanitize(dailyTabCfg).dashboardTab == DashboardTab::Daily,
               "Config_PreservesDailyTab");

    // Equals diff detection
    UserConfiguration a{};
    UserConfiguration b{};
    ExpectTrue(ConfigManager::Equals(a, b), "Config_EqualsDefaults");
    b.widgetLocked = false;
    ExpectTrue(!ConfigManager::Equals(a, b), "Config_EqualsDetectsLockDiff");
    b = a;
    b.widgetOpacityPct = 85;
    ExpectTrue(!ConfigManager::Equals(a, b), "Config_EqualsDetectsOpacityDiff");
    b = a;
    b.notesMarkdown = false;
    ExpectTrue(!ConfigManager::Equals(a, b), "Config_EqualsDetectsMarkdownDiff");

    // Isolated HKCU Registry round-trip
    const std::wstring testKey =
        L"Software\\TaskNotes_UnitTest_" + std::to_wstring(GetCurrentProcessId());
    TempRegistryTreeGuard guard{testKey};
    ConfigManager         mgr(testKey);

    const UserConfiguration missingDefaults = mgr.Load();
    ExpectTrue(ConfigManager::Equals(missingDefaults, UserConfiguration{}),
               "Config_LoadMissingReturnsDefaults");

    UserConfiguration custom{};
    custom.widgetEnabled       = false;
    custom.widgetTheme         = WidgetThemeMode::Light;
    custom.widgetLocked        = false;
    custom.widgetTopmost       = true;
    custom.widgetOpacityPct    = 85;
    custom.widgetSize          = WidgetSizePreset::Large;
    custom.widgetShowCompleted = true;
    custom.widgetPosX          = -900;
    custom.widgetPosY          = 120;
    custom.dashboardTab          = DashboardTab::Notes;
    custom.dashboardX            = 240;
    custom.dashboardY            = 180;
    custom.dashboardWidth        = 760;
    custom.dashboardHeight       = 600;
    custom.activeNotePageId      = 7;
    custom.notesWordWrap         = false;
    custom.notesAutoSave         = false;
    custom.notesMonospace        = true;
    custom.notesFontSizePt       = 12;
    custom.notesSidebarCollapsed = true;
    custom.notesMarkdown         = false;

    ExpectTrue(mgr.Save(custom), "Config_SaveSucceeds");
    const UserConfiguration loaded = mgr.Load();
    ExpectTrue(ConfigManager::Equals(loaded, custom), "Config_RoundTripMatchesExact");

    ExpectTrue(mgr.ResetToDefaults(), "Config_ResetToDefaultsSucceeds");
    ExpectTrue(ConfigManager::Equals(mgr.Load(), UserConfiguration{}),
               "Config_LoadAfterResetMatchesDefaults");

    return gCfgFailures;
}
