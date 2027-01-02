#include "tasknotes/config/ConfigManager.h"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace tasknotes::config {

namespace {

struct RegKeyGuard {
    HKEY key = nullptr;

    RegKeyGuard() = default;
    ~RegKeyGuard() {
        if (key != nullptr) {
            RegCloseKey(key);
        }
    }

    RegKeyGuard(const RegKeyGuard&) = delete;
    RegKeyGuard& operator=(const RegKeyGuard&) = delete;
};

bool ReadDwordValue(HKEY key, const wchar_t* valueName, DWORD& outValue) noexcept {
    DWORD size = sizeof(DWORD);
    DWORD type = 0;
    const LSTATUS status = RegQueryValueExW(
        key, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&outValue), &size);
    return (status == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(DWORD));
}

bool WriteDwordValue(HKEY key, const wchar_t* valueName, DWORD value) noexcept {
    const LSTATUS status = RegSetValueExW(
        key, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(DWORD));
    return status == ERROR_SUCCESS;
}

} // namespace

ConfigManager::ConfigManager(std::wstring configKeyPath)
    : configKeyPath_(std::move(configKeyPath)) {}

model::UserConfiguration ConfigManager::Sanitize(const model::UserConfiguration& raw) noexcept {
    model::UserConfiguration clean = raw;

    if (clean.widgetTheme != model::WidgetThemeMode::Auto &&
        clean.widgetTheme != model::WidgetThemeMode::Dark &&
        clean.widgetTheme != model::WidgetThemeMode::Light) {
        clean.widgetTheme = model::WidgetThemeMode::Auto;
    }

    if (clean.widgetSize != model::WidgetSizePreset::Compact &&
        clean.widgetSize != model::WidgetSizePreset::Medium &&
        clean.widgetSize != model::WidgetSizePreset::Large) {
        clean.widgetSize = model::WidgetSizePreset::Medium;
    }

    if (clean.dashboardTab != model::DashboardTab::Tasks &&
        clean.dashboardTab != model::DashboardTab::Settings &&
        clean.dashboardTab != model::DashboardTab::Notes &&
        clean.dashboardTab != model::DashboardTab::Scratchpad &&
        clean.dashboardTab != model::DashboardTab::Daily) {
        clean.dashboardTab = model::DashboardTab::Tasks;
    }

    clean.widgetOpacityPct = std::clamp<uint8_t>(
        clean.widgetOpacityPct, constants::kMinOpacityPct, constants::kMaxOpacityPct);
    clean.dashboardWidth = std::clamp(
        clean.dashboardWidth, constants::kMinDashboardWidth, constants::kMaxDashboardWidth);
    clean.dashboardHeight = std::clamp(
        clean.dashboardHeight, constants::kMinDashboardHeight, constants::kMaxDashboardHeight);
    clean.notesFontSizePt = std::clamp<uint8_t>(
        clean.notesFontSizePt, constants::kMinNotesFontPt, constants::kMaxNotesFontPt);

    return clean;
}

bool ConfigManager::Equals(const model::UserConfiguration& a,
                           const model::UserConfiguration& b) noexcept {
    return a.widgetEnabled == b.widgetEnabled && a.widgetTheme == b.widgetTheme &&
           a.widgetLocked == b.widgetLocked && a.widgetTopmost == b.widgetTopmost &&
           a.widgetOpacityPct == b.widgetOpacityPct && a.widgetSize == b.widgetSize &&
           a.widgetShowCompleted == b.widgetShowCompleted && a.widgetPosX == b.widgetPosX &&
           a.widgetPosY == b.widgetPosY && a.dashboardTab == b.dashboardTab &&
           a.dashboardX == b.dashboardX && a.dashboardY == b.dashboardY &&
           a.dashboardWidth == b.dashboardWidth && a.dashboardHeight == b.dashboardHeight &&
           a.activeNotePageId == b.activeNotePageId && a.notesWordWrap == b.notesWordWrap &&
           a.notesAutoSave == b.notesAutoSave && a.notesMonospace == b.notesMonospace &&
           a.notesFontSizePt == b.notesFontSizePt &&
           a.notesSidebarCollapsed == b.notesSidebarCollapsed &&
           a.notesMarkdown == b.notesMarkdown;
}

model::UserConfiguration ConfigManager::Load() const {
    model::UserConfiguration config{};

    RegKeyGuard guard{};
    const LSTATUS status = RegOpenKeyExW(
        HKEY_CURRENT_USER, configKeyPath_.c_str(), 0, KEY_READ, &guard.key);
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return config;
    }

    DWORD val = 0;
    if (ReadDwordValue(guard.key, constants::kRegValWidgetEnabled, val)) {
        config.widgetEnabled = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetTheme, val)) {
        config.widgetTheme = static_cast<model::WidgetThemeMode>(val);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetLocked, val)) {
        config.widgetLocked = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetTopmost, val)) {
        config.widgetTopmost = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetOpacityPct, val)) {
        config.widgetOpacityPct =
            static_cast<uint8_t>(std::min<DWORD>(val, constants::kMaxOpacityPct));
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetSize, val)) {
        config.widgetSize = static_cast<model::WidgetSizePreset>(val);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetShowCompleted, val)) {
        config.widgetShowCompleted = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetPosX, val)) {
        config.widgetPosX = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValWidgetPosY, val)) {
        config.widgetPosY = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardTab, val)) {
        config.dashboardTab = static_cast<model::DashboardTab>(val);
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardX, val)) {
        config.dashboardX = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardY, val)) {
        config.dashboardY = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardWidth, val)) {
        config.dashboardWidth = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValDashboardHeight, val)) {
        config.dashboardHeight = static_cast<int>(static_cast<int32_t>(val));
    }
    if (ReadDwordValue(guard.key, constants::kRegValActiveNotePageId, val)) {
        config.activeNotePageId = static_cast<uint32_t>(val);
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesWordWrap, val)) {
        config.notesWordWrap = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesAutoSave, val)) {
        config.notesAutoSave = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesMonospace, val)) {
        config.notesMonospace = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesFontSizePt, val)) {
        config.notesFontSizePt =
            static_cast<uint8_t>(std::min<DWORD>(val, constants::kMaxNotesFontPt));
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesSidebarCollapsed, val)) {
        config.notesSidebarCollapsed = (val != 0);
    }
    if (ReadDwordValue(guard.key, constants::kRegValNotesMarkdown, val)) {
        config.notesMarkdown = (val != 0);
    }

    return Sanitize(config);
}

bool ConfigManager::Save(const model::UserConfiguration& config) const {
    const model::UserConfiguration clean = Sanitize(config);

    RegKeyGuard guard{};
    DWORD       disposition = 0;
    const LSTATUS status = RegCreateKeyExW(HKEY_CURRENT_USER,
                                           configKeyPath_.c_str(),
                                           0,
                                           nullptr,
                                           REG_OPTION_NON_VOLATILE,
                                           KEY_WRITE,
                                           nullptr,
                                           &guard.key,
                                           &disposition);
    if (status != ERROR_SUCCESS || guard.key == nullptr) {
        return false;
    }

    bool ok = true;
    ok &= WriteDwordValue(guard.key, constants::kRegValWidgetEnabled, clean.widgetEnabled ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValWidgetTheme, static_cast<DWORD>(clean.widgetTheme));
    ok &= WriteDwordValue(guard.key, constants::kRegValWidgetLocked, clean.widgetLocked ? 1U : 0U);
    ok &= WriteDwordValue(guard.key, constants::kRegValWidgetTopmost, clean.widgetTopmost ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValWidgetOpacityPct, static_cast<DWORD>(clean.widgetOpacityPct));
    ok &= WriteDwordValue(
        guard.key, constants::kRegValWidgetSize, static_cast<DWORD>(clean.widgetSize));
    ok &= WriteDwordValue(
        guard.key, constants::kRegValWidgetShowCompleted, clean.widgetShowCompleted ? 1U : 0U);
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValWidgetPosX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.widgetPosX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValWidgetPosY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.widgetPosY)));
    ok &= WriteDwordValue(
        guard.key, constants::kRegValDashboardTab, static_cast<DWORD>(clean.dashboardTab));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDashboardX,
                          static_cast<DWORD>(static_cast<int32_t>(clean.dashboardX)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDashboardY,
                          static_cast<DWORD>(static_cast<int32_t>(clean.dashboardY)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDashboardWidth,
                          static_cast<DWORD>(static_cast<int32_t>(clean.dashboardWidth)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValDashboardHeight,
                          static_cast<DWORD>(static_cast<int32_t>(clean.dashboardHeight)));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValActiveNotePageId,
                          static_cast<DWORD>(clean.activeNotePageId));
    ok &= WriteDwordValue(
        guard.key, constants::kRegValNotesWordWrap, clean.notesWordWrap ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValNotesAutoSave, clean.notesAutoSave ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValNotesMonospace, clean.notesMonospace ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValNotesFontSizePt, static_cast<DWORD>(clean.notesFontSizePt));
    ok &= WriteDwordValue(guard.key,
                          constants::kRegValNotesSidebarCollapsed,
                          clean.notesSidebarCollapsed ? 1U : 0U);
    ok &= WriteDwordValue(
        guard.key, constants::kRegValNotesMarkdown, clean.notesMarkdown ? 1U : 0U);

    return ok;
}

bool ConfigManager::ResetToDefaults() const {
    const model::UserConfiguration defaults{};
    return Save(defaults);
}

} // namespace tasknotes::config
