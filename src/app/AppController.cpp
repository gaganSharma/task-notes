#include "tasknotes/app/AppController.h"

#include "resource.h"

#include <algorithm>
#include <utility>

namespace tasknotes::app {

namespace {

constexpr UINT_PTR kTimerDailyCheck      = 301;
constexpr UINT     kDailyCheckIntervalMs = 60000;

using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
using GetDpiForWindowFn               = UINT(WINAPI*)(HWND);

void EnablePerMonitorV2Dpi() noexcept {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 == nullptr) {
        return;
    }
    FARPROC raw = GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    auto fn = reinterpret_cast<SetProcessDpiAwarenessContextFn>(reinterpret_cast<void*>(raw));
    if (fn != nullptr) {
        fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
}

int QueryDpiForWindow(HWND hwnd) noexcept {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 != nullptr && hwnd != nullptr) {
        FARPROC raw = GetProcAddress(user32, "GetDpiForWindow");
        auto fn = reinterpret_cast<GetDpiForWindowFn>(reinterpret_cast<void*>(raw));
        if (fn != nullptr) {
            const UINT dpi = fn(hwnd);
            if (dpi > 0) {
                return static_cast<int>(dpi);
            }
        }
    }
    HDC screenDc = GetDC(nullptr);
    int dpi      = constants::kBaseDpi;
    if (screenDc != nullptr) {
        dpi = GetDeviceCaps(screenDc, LOGPIXELSX);
        ReleaseDC(nullptr, screenDc);
    }
    return (dpi > 0) ? dpi : constants::kBaseDpi;
}

} // namespace

AppController::AppController(std::wstring mutexName, config::ConfigManager configManager)
    : mutexName_(std::move(mutexName)), configManager_(std::move(configManager)) {}

AppController::~AppController() {
    RemoveTrayIcon();
    desktopWidget_.Shutdown();
    dashboardWindow_.Shutdown();
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        KillTimer(sentinelHwnd_, kTimerDailyCheck);
        DestroyWindow(sentinelHwnd_);
        sentinelHwnd_ = nullptr;
    }
    ReleaseSingleInstanceMutex();
}

bool AppController::AcquireSingleInstanceMutex() {
    if (singleInstanceMutex_ != nullptr) {
        return true;
    }
    singleInstanceMutex_ = CreateMutexW(nullptr, TRUE, mutexName_.c_str());
    if (singleInstanceMutex_ == nullptr) {
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        ReleaseSingleInstanceMutex();
        return false;
    }
    return true;
}

void AppController::ReleaseSingleInstanceMutex() noexcept {
    if (singleInstanceMutex_ != nullptr) {
        CloseHandle(singleInstanceMutex_);
        singleInstanceMutex_ = nullptr;
    }
}

model::SystemTheme AppController::DetectSystemTheme() noexcept {
    HKEY  key   = nullptr;
    DWORD value = 0;
    DWORD size  = sizeof(DWORD);
    const LSTATUS status =
        RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0,
                      KEY_READ,
                      &key);
    if (status == ERROR_SUCCESS && key != nullptr) {
        DWORD type = 0;
        if (RegQueryValueExW(key,
                             L"AppsUseLightTheme",
                             nullptr,
                             &type,
                             reinterpret_cast<LPBYTE>(&value),
                             &size) == ERROR_SUCCESS &&
            type == REG_DWORD) {
            RegCloseKey(key);
            return (value != 0) ? model::SystemTheme::Light : model::SystemTheme::Dark;
        }
        RegCloseKey(key);
    }
    return model::SystemTheme::Dark;
}

CommandOutcome AppController::ReduceTrayCommand(UINT                      commandId,
                                                model::UserConfiguration& config) noexcept {
    CommandOutcome out{};
    switch (commandId) {
        case IDM_OPEN_DASHBOARD:
            out.openDashboard = true;
            break;
        case IDM_OPEN_DAILY:
            out.openDaily = true;
            break;
        case IDM_OPEN_SCRATCHPAD:
            out.openScratchpad = true;
            break;
        case IDM_OPEN_NOTES:
            out.openNotes = true;
            break;
        case IDM_OPEN_SETTINGS:
            out.openSettings = true;
            break;
        case IDM_TOGGLE_WIDGET:
            config.widgetEnabled = !config.widgetEnabled;
            out.configChanged    = true;
            break;
        case IDM_TOGGLE_LOCK:
            config.widgetLocked = !config.widgetLocked;
            out.configChanged   = true;
            break;
        case IDM_RESET_WIDGET_POS:
            config.widgetPosX  = constants::kUnsetWindowCoord;
            config.widgetPosY  = constants::kUnsetWindowCoord;
            out.configChanged  = true;
            out.resetWidgetPos = true;
            break;
        case IDM_EXIT:
            out.requestExit = true;
            break;
        default:
            break;
    }
    return out;
}

bool AppController::RegisterSentinelClass(HINSTANCE instance) const {
    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc   = &AppController::StaticSentinelWndProc;
    wc.hInstance     = instance;
    wc.lpszClassName = constants::kSentinelWindowClassName;
    return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

bool AppController::CreateSentinelWindow(HINSTANCE instance) {
    sentinelHwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                    constants::kSentinelWindowClassName,
                                    L"TaskNotes Sentinel",
                                    WS_POPUP,
                                    0,
                                    0,
                                    0,
                                    0,
                                    nullptr,
                                    nullptr,
                                    instance,
                                    this);
    return sentinelHwnd_ != nullptr;
}

void AppController::AddTrayIcon() {
    if (sentinelHwnd_ == nullptr || instance_ == nullptr) {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize           = sizeof(NOTIFYICONDATAW);
    nid.hWnd             = sentinelHwnd_;
    nid.uID              = constants::kTrayIconId;
    nid.uFlags           = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = constants::kTrayCallbackMsg;
    nid.hIcon            = static_cast<HICON>(LoadImageW(instance_,
                                                         MAKEINTRESOURCEW(IDI_APP_ICON),
                                                         IMAGE_ICON,
                                                         GetSystemMetrics(SM_CXSMICON),
                                                         GetSystemMetrics(SM_CYSMICON),
                                                         LR_SHARED));
    lstrcpynW(nid.szTip, L"TaskNotes \x2014 Tasks & Homescreen Notes", ARRAYSIZE(nid.szTip));
    if (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE) {
        trayIconAdded_ = true;
    }
}

void AppController::RemoveTrayIcon() noexcept {
    if (!trayIconAdded_ || sentinelHwnd_ == nullptr) {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd   = sentinelHwnd_;
    nid.uID    = constants::kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayIconAdded_ = false;
}

void AppController::ShowTrayContextMenu(int screenX, int screenY) {
    if (sentinelHwnd_ == nullptr) {
        return;
    }
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }

    AppendMenuW(menu, MF_STRING, IDM_OPEN_DASHBOARD, L"Open Tasks Dashboard");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_DAILY, L"Open Daily Scheduler");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_SCRATCHPAD, L"Open Scratchpad");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_NOTES, L"Open Notes (Notepad)");
    AppendMenuW(menu, MF_STRING, IDM_OPEN_SETTINGS, L"Settings...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu,
                MF_STRING | (config_.widgetEnabled ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_WIDGET,
                L"Show Homescreen Widget");
    AppendMenuW(menu,
                MF_STRING | (config_.widgetLocked ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_LOCK,
                L"Lock Widget Position");
    AppendMenuW(menu, MF_STRING, IDM_RESET_WIDGET_POS, L"Reset Widget Position");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit TaskNotes");

    SetForegroundWindow(sentinelHwnd_);
    const UINT cmd = TrackPopupMenu(
        menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, screenX, screenY, 0, sentinelHwnd_, nullptr);
    PostMessageW(sentinelHwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (cmd != 0) {
        OnTrayCommand(cmd);
    }
}

void AppController::SaveConfigIfDirty() {
    if (!config::ConfigManager::Equals(config_, lastSavedConfig_)) {
        if (configManager_.Save(config_)) {
            lastSavedConfig_ = config_;
        }
    }
}

ui::DesktopNotesViewModel AppController::BuildDesktopNotesViewModel() const noexcept {
    ui::DesktopNotesViewModel vm{};
    vm.items                = &todoStore_.Items();
    vm.viewMode             = widgetViewMode_;
    vm.scratchpadHasContent = !scratchpadBuffer_.empty();
    vm.systemTheme          = systemTheme_;
    vm.themeMode            = config_.widgetTheme;
    vm.sizePreset           = config_.widgetSize;
    vm.locked               = config_.widgetLocked;
    vm.topmost              = config_.widgetTopmost;
    vm.showCompleted        = config_.widgetShowCompleted;
    vm.notesWordWrap        = config_.notesWordWrap;
    vm.notesMonospace       = config_.notesMonospace;
    vm.notesFontSizePt      = config_.notesFontSizePt;
    vm.opacityPct           = config_.widgetOpacityPct;
    vm.dpiScale             = QueryDpiForWindow(desktopWidget_.GetHwnd());
    return vm;
}

ui::DashboardViewModel AppController::BuildDashboardViewModel() const noexcept {
    ui::DashboardViewModel vm{};
    vm.todos           = &todoStore_.Items();
    vm.totalNotesCount = notesStore_.PageCount();
    vm.config          = config_;
    vm.systemTheme     = systemTheme_;
    vm.dpiScale        = QueryDpiForWindow(dashboardWindow_.GetHwnd());

    const notes::NotePageMeta* activeMeta = notesStore_.FindMeta(config_.activeNotePageId);
    vm.notes.pages            = &filteredNotes_;
    vm.notes.activePageId     = (activeMeta != nullptr) ? activeMeta->id : 0;
    vm.notes.activePagePinned = (activeMeta != nullptr) ? activeMeta->pinned : false;
    vm.notes.activeUpdatedUtc = (activeMeta != nullptr) ? activeMeta->updatedUtc : 0;
    vm.notes.canUndoDelete    = notesStore_.CanUndoDelete();
    vm.notes.wordWrap         = config_.notesWordWrap;
    vm.notes.autoSave         = config_.notesAutoSave;
    vm.notes.monospace        = config_.notesMonospace;
    vm.notes.markdownEnabled  = config_.notesMarkdown;
    vm.notes.fontSizePt       = config_.notesFontSizePt;
    vm.notes.systemTheme      = systemTheme_;
    vm.notes.dpiScale         = vm.dpiScale;
    vm.notes.searchQuery      = notesSearchQuery_;

    vm.scratchpad.wordWrap    = config_.notesWordWrap;
    vm.scratchpad.monospace   = config_.notesMonospace;
    vm.scratchpad.fontSizePt  = config_.notesFontSizePt;
    vm.scratchpad.systemTheme = systemTheme_;
    vm.scratchpad.dpiScale    = vm.dpiScale;

    const std::wstring todayYmd = lastDailyCheckDate_.empty()
                                      ? schedule::DailyScheduler::CurrentLocalDate()
                                      : lastDailyCheckDate_;
    vm.daily.subView          = dailySubView_;
    vm.daily.scheduledTasks   = &dailyScheduler_.Tasks();
    vm.daily.scheduledStats   = &dailyTaskStats_;
    vm.daily.historyRecords   = &selectedDailyRecords_;
    vm.daily.recentSummaries  = &recentDailySummaries_;
    vm.daily.todayYmd         = todayYmd;
    vm.daily.selectedDateYmd  = selectedDailyDate_.empty() ? todayYmd : selectedDailyDate_;
    vm.daily.canGoPrevDate    = dailyCanGoPrev_;
    vm.daily.canGoNextDate    = dailyCanGoNext_;
    vm.daily.systemTheme      = systemTheme_;
    vm.daily.dpiScale         = vm.dpiScale;
    return vm;
}

ui::DashboardBounds AppController::BuildDashboardBounds() const noexcept {
    return ui::DashboardBounds{
        config_.dashboardX, config_.dashboardY, config_.dashboardWidth, config_.dashboardHeight};
}

void AppController::RefreshAllViews() {
    desktopWidget_.ApplyState(
        config_.widgetEnabled, config_.widgetPosX, config_.widgetPosY, BuildDesktopNotesViewModel());
    if (dashboardWindow_.IsVisible()) {
        dashboardWindow_.UpdateState(BuildDashboardViewModel());
    }
}

void AppController::OpenDashboard(model::DashboardTab tab) {
    if (config_.dashboardTab == model::DashboardTab::Notes && tab != model::DashboardTab::Notes) {
        dashboardWindow_.FlushNotesIfDirty();
    }
    if (config_.dashboardTab != tab) {
        config_.dashboardTab = tab;
        SaveConfigIfDirty();
    }
    if (tab == model::DashboardTab::Notes) {
        EnsureActiveNoteLoaded(false);
    } else if (tab == model::DashboardTab::Scratchpad) {
        syncingScratchpad_ = true;
        dashboardWindow_.SetScratchpadText(scratchpadBuffer_);
        syncingScratchpad_ = false;
    } else if (tab == model::DashboardTab::Daily) {
        CheckAndRunDailyRefresh(false);
        RebuildDailyViewCache();
    }
    dashboardWindow_.Show(BuildDashboardViewModel(), BuildDashboardBounds());
}

void AppController::RebuildDailyViewCache() {
    const std::wstring today = schedule::DailyScheduler::CurrentLocalDate();
    if (lastDailyCheckDate_.empty()) {
        lastDailyCheckDate_ = today;
    }

    dailyTaskStats_.clear();
    dailyTaskStats_.reserve(dailyScheduler_.Tasks().size());
    for (const auto& task : dailyScheduler_.Tasks()) {
        dailyTaskStats_.push_back(dailyScheduler_.GetTaskStats(task.id, today));
    }

    recentDailySummaries_ = dailyScheduler_.GetRecentDaySummaries(7);

    std::vector<std::wstring> navDates = dailyScheduler_.GetRecordedDates();
    if (std::find(navDates.begin(), navDates.end(), today) == navDates.end()) {
        navDates.insert(navDates.begin(), today);
    }

    if (selectedDailyDate_.empty() ||
        std::find(navDates.begin(), navDates.end(), selectedDailyDate_) == navDates.end()) {
        selectedDailyDate_ = today;
    }

    const auto   it  = std::find(navDates.begin(), navDates.end(), selectedDailyDate_);
    const size_t idx = (it != navDates.end()) ? static_cast<size_t>(it - navDates.begin()) : 0;
    dailyCanGoPrev_  = (idx + 1 < navDates.size());
    dailyCanGoNext_  = (idx > 0);

    selectedDailyRecords_ = dailyScheduler_.GetRecordsForDate(selectedDailyDate_);
}

bool AppController::CheckAndRunDailyRefresh(bool forceResetAll) {
    const std::wstring today      = schedule::DailyScheduler::CurrentLocalDate();
    const bool         dateRolled = (!lastDailyCheckDate_.empty() && lastDailyCheckDate_ != today);
    const std::wstring prevToday  = lastDailyCheckDate_;
    lastDailyCheckDate_           = today;

    const size_t refreshed = dailyScheduler_.RefreshForDate(today, todoStore_, forceResetAll);
    if (dateRolled && (selectedDailyDate_.empty() || selectedDailyDate_ == prevToday)) {
        selectedDailyDate_ = today;
    }
    if (refreshed > 0 || dateRolled) {
        RebuildDailyViewCache();
        return true;
    }
    return false;
}

void AppController::SyncDailyStatusForTodo(uint64_t todoId) {
    const auto* item = todoStore_.FindById(todoId);
    if (item == nullptr || item->dailyScheduleId == 0) {
        return;
    }
    const std::wstring today = schedule::DailyScheduler::CurrentLocalDate();
    if (dailyScheduler_.RecordTaskStatus(today, item->dailyScheduleId, item->text, item->completed)) {
        RebuildDailyViewCache();
    }
}

void AppController::OnDailyAction(ui::DailyViewAction action,
                                  uint64_t            itemId,
                                  const std::wstring& dateYmd) {
    switch (action) {
        case ui::DailyViewAction::ShowScheduled:
            dailySubView_ = ui::DailySubView::Scheduled;
            RebuildDailyViewCache();
            RefreshAllViews();
            return;

        case ui::DailyViewAction::ShowHistory:
            dailySubView_ = ui::DailySubView::History;
            RebuildDailyViewCache();
            RefreshAllViews();
            return;

        case ui::DailyViewAction::RefreshToday:
            CheckAndRunDailyRefresh(true);
            RebuildDailyViewCache();
            RefreshAllViews();
            return;

        case ui::DailyViewAction::ToggleScheduledTask:
            if (dailyScheduler_.ToggleScheduledTask(itemId)) {
                const auto* task = dailyScheduler_.FindTask(itemId);
                if (task != nullptr && task->enabled) {
                    dailyScheduler_.RefreshForDate(
                        schedule::DailyScheduler::CurrentLocalDate(), todoStore_, false);
                }
                RebuildDailyViewCache();
                RefreshAllViews();
            }
            return;

        case ui::DailyViewAction::DeleteScheduledTask:
            if (dailyScheduler_.DeleteScheduledTask(itemId)) {
                todoStore_.UnlinkDailyScheduleId(itemId);
                RebuildDailyViewCache();
                RefreshAllViews();
            }
            return;

        case ui::DailyViewAction::PrevDate:
        case ui::DailyViewAction::NextDate: {
            const std::wstring        today    = schedule::DailyScheduler::CurrentLocalDate();
            std::vector<std::wstring> navDates = dailyScheduler_.GetRecordedDates();
            if (std::find(navDates.begin(), navDates.end(), today) == navDates.end()) {
                navDates.insert(navDates.begin(), today);
            }
            const auto   it  = std::find(navDates.begin(), navDates.end(), selectedDailyDate_);
            const size_t idx = (it != navDates.end()) ? static_cast<size_t>(it - navDates.begin()) : 0;
            if (action == ui::DailyViewAction::PrevDate && idx + 1 < navDates.size()) {
                selectedDailyDate_ = navDates[idx + 1];
            } else if (action == ui::DailyViewAction::NextDate && idx > 0) {
                selectedDailyDate_ = navDates[idx - 1];
            }
            RebuildDailyViewCache();
            RefreshAllViews();
            return;
        }

        case ui::DailyViewAction::SelectToday:
            selectedDailyDate_ = schedule::DailyScheduler::CurrentLocalDate();
            RebuildDailyViewCache();
            RefreshAllViews();
            return;

        case ui::DailyViewAction::SelectSummaryDate:
            if (!dateYmd.empty()) {
                selectedDailyDate_ = dateYmd;
                RebuildDailyViewCache();
                RefreshAllViews();
            }
            return;

        default:
            return;
    }
}

void AppController::OnDailyTaskAdded(const std::wstring& text) {
    if (dailyScheduler_.AddScheduledTask(text) != 0) {
        dailyScheduler_.RefreshForDate(
            schedule::DailyScheduler::CurrentLocalDate(), todoStore_, false);
        RebuildDailyViewCache();
        RefreshAllViews();
    }
}

void AppController::RebuildFilteredNotes() {
    filteredNotes_ = notesStore_.FilterPages(notesSearchQuery_);
}

void AppController::EnsureActiveNoteLoaded(bool focusTitle) {
    uint64_t targetId = config_.activeNotePageId;
    if (targetId == 0 || notesStore_.FindMeta(targetId) == nullptr) {
        targetId = notesStore_.Pages().empty() ? 0 : notesStore_.Pages().front().id;
        if (config_.activeNotePageId != static_cast<uint32_t>(targetId)) {
            config_.activeNotePageId = static_cast<uint32_t>(targetId);
            SaveConfigIfDirty();
        }
    }

    if (targetId == 0) {
        dashboardWindow_.ClearNotePage();
        return;
    }

    if (dashboardWindow_.LoadedNotePageId() != targetId) {
        const auto loaded = notesStore_.LoadPage(targetId);
        if (loaded.has_value()) {
            dashboardWindow_.LoadNotePage(*loaded, focusTitle);
        } else {
            dashboardWindow_.ClearNotePage();
        }
    }
}

void AppController::OnNotesAction(ui::NotesAction action, uint64_t pageId) {
    switch (action) {
        case ui::NotesAction::NewPage: {
            dashboardWindow_.FlushNotesIfDirty();
            const notes::NotePageMeta meta = notesStore_.CreatePage();
            if (!notesSearchQuery_.empty()) {
                notesSearchQuery_.clear();
                dashboardWindow_.ClearNotesSearch();
            }
            config_.activeNotePageId = static_cast<uint32_t>(meta.id);
            config_.dashboardTab     = model::DashboardTab::Notes;
            SaveConfigIfDirty();
            RebuildFilteredNotes();
            RefreshAllViews();
            const auto loaded = notesStore_.LoadPage(meta.id);
            if (loaded.has_value()) {
                dashboardWindow_.LoadNotePage(*loaded, true);
            }
            RefreshAllViews();
            return;
        }
        case ui::NotesAction::SelectPage: {
            if (pageId == 0 || notesStore_.FindMeta(pageId) == nullptr) {
                return;
            }
            if (dashboardWindow_.LoadedNotePageId() != pageId) {
                dashboardWindow_.FlushNotesIfDirty();
            }
            config_.activeNotePageId = static_cast<uint32_t>(pageId);
            config_.dashboardTab     = model::DashboardTab::Notes;
            SaveConfigIfDirty();
            EnsureActiveNoteLoaded(false);
            RefreshAllViews();
            return;
        }
        case ui::NotesAction::TogglePinPage: {
            const uint64_t targetId = (pageId != 0) ? pageId : config_.activeNotePageId;
            if (targetId == 0) {
                return;
            }
            dashboardWindow_.FlushNotesIfDirty();
            if (notesStore_.TogglePin(targetId)) {
                RebuildFilteredNotes();
                RefreshAllViews();
            }
            return;
        }
        case ui::NotesAction::DeletePage: {
            const uint64_t targetId = (pageId != 0) ? pageId : config_.activeNotePageId;
            if (targetId == 0) {
                return;
            }
            const bool deletingActive = (targetId == config_.activeNotePageId);
            if (!deletingActive) {
                dashboardWindow_.FlushNotesIfDirty();
            } else {
                dashboardWindow_.ClearNotePage();
            }
            if (notesStore_.DeletePage(targetId)) {
                RebuildFilteredNotes();
                if (deletingActive) {
                    const uint64_t nextId = !filteredNotes_.empty()
                                                ? filteredNotes_.front().id
                                                : (!notesStore_.Pages().empty()
                                                       ? notesStore_.Pages().front().id
                                                       : 0);
                    config_.activeNotePageId = static_cast<uint32_t>(nextId);
                    SaveConfigIfDirty();
                    EnsureActiveNoteLoaded(false);
                }
                RefreshAllViews();
            }
            return;
        }
        case ui::NotesAction::UndoDelete: {
            dashboardWindow_.FlushNotesIfDirty();
            const auto restoredId = notesStore_.UndoLastDelete();
            if (restoredId.has_value()) {
                config_.activeNotePageId = static_cast<uint32_t>(*restoredId);
                config_.dashboardTab     = model::DashboardTab::Notes;
                SaveConfigIfDirty();
                RebuildFilteredNotes();
                EnsureActiveNoteLoaded(false);
                RefreshAllViews();
            }
            return;
        }
        case ui::NotesAction::SavePage:
            dashboardWindow_.FlushNotesIfDirty();
            RefreshAllViews();
            return;
        default:
            return;
    }
}

void AppController::OnNotesSave(uint64_t            pageId,
                                const std::wstring& title,
                                const std::wstring& body) {
    if (notesStore_.SavePage(pageId, title, body)) {
        RebuildFilteredNotes();
        RefreshAllViews();
    }
}

void AppController::OnNotesSearchChanged(const std::wstring& query) {
    notesSearchQuery_ = query;
    RebuildFilteredNotes();
    RefreshAllViews();
}

void AppController::OnDesktopNotesAction(ui::DesktopNotesAction action, uint64_t itemId) {
    if (action == ui::DesktopNotesAction::ToggleItem) {
        if (todoStore_.ToggleTask(itemId)) {
            SyncDailyStatusForTodo(itemId);
            RefreshAllViews();
        }
    } else if (action == ui::DesktopNotesAction::OpenDashboard) {
        OpenDashboard((widgetViewMode_ == ui::WidgetViewMode::Scratchpad)
                          ? model::DashboardTab::Scratchpad
                          : model::DashboardTab::Tasks);
    } else if (action == ui::DesktopNotesAction::CreateNewTask) {
        if (widgetViewMode_ != ui::WidgetViewMode::Tasks) {
            widgetViewMode_ = ui::WidgetViewMode::Tasks;
            RefreshAllViews();
            desktopWidget_.ShowTaskInput();
        } else {
            desktopWidget_.ToggleTaskInput();
        }
    } else if (action == ui::DesktopNotesAction::ToggleScratchpadMode) {
        desktopWidget_.HideTaskInput(false);
        widgetViewMode_ = (widgetViewMode_ == ui::WidgetViewMode::Tasks)
                              ? ui::WidgetViewMode::Scratchpad
                              : ui::WidgetViewMode::Tasks;
        if (widgetViewMode_ == ui::WidgetViewMode::Scratchpad) {
            syncingScratchpad_ = true;
            desktopWidget_.SetScratchpadText(scratchpadBuffer_);
            syncingScratchpad_ = false;
        }
        RefreshAllViews();
    } else if (action == ui::DesktopNotesAction::ClearScratchpad) {
        scratchpadBuffer_.clear();
        syncingScratchpad_ = true;
        desktopWidget_.SetScratchpadText(L"");
        dashboardWindow_.SetScratchpadText(L"");
        syncingScratchpad_ = false;
        RefreshAllViews();
    } else if (action == ui::DesktopNotesAction::CreateNewNote) {
        dashboardWindow_.FlushNotesIfDirty();
        const notes::NotePageMeta meta = notesStore_.CreatePage();
        if (!notesSearchQuery_.empty()) {
            notesSearchQuery_.clear();
            dashboardWindow_.ClearNotesSearch();
        }
        config_.activeNotePageId = static_cast<uint32_t>(meta.id);
        config_.dashboardTab     = model::DashboardTab::Notes;
        SaveConfigIfDirty();
        RebuildFilteredNotes();
        dashboardWindow_.Show(BuildDashboardViewModel(), BuildDashboardBounds());
        if (const auto loaded = notesStore_.LoadPage(meta.id)) {
            dashboardWindow_.LoadNotePage(*loaded, true);
        }
        RefreshAllViews();
    }
}

void AppController::OnDesktopNotesMoved(int x, int y) {
    config_.widgetPosX = x;
    config_.widgetPosY = y;
    SaveConfigIfDirty();
}

void AppController::OnWidgetScratchpadChanged(const std::wstring& text) {
    if (syncingScratchpad_) {
        return;
    }
    syncingScratchpad_ = true;
    scratchpadBuffer_  = text;
    dashboardWindow_.SetScratchpadText(scratchpadBuffer_);
    syncingScratchpad_ = false;
}

void AppController::OnDashboardScratchpadChanged(const std::wstring& text) {
    if (syncingScratchpad_) {
        return;
    }
    syncingScratchpad_ = true;
    scratchpadBuffer_  = text;
    desktopWidget_.SetScratchpadText(scratchpadBuffer_);
    syncingScratchpad_ = false;
}

void AppController::OnTodoAdded(const std::wstring& text) {
    if (todoStore_.AddTask(text) != 0) {
        RefreshAllViews();
    }
}

void AppController::OnDashboardBoundsChanged(int x, int y, int width, int height) {
    config_.dashboardX      = x;
    config_.dashboardY      = y;
    config_.dashboardWidth  = width;
    config_.dashboardHeight = height;
    config_                 = config::ConfigManager::Sanitize(config_);
    SaveConfigIfDirty();
}

void AppController::OnDashboardAction(ui::DashboardAction action, uint64_t itemId) {
    bool changed = false;
    switch (action) {
        case ui::DashboardAction::SelectTabTasks:
            dashboardWindow_.FlushNotesIfDirty();
            config_.dashboardTab = model::DashboardTab::Tasks;
            changed              = true;
            break;
        case ui::DashboardAction::SelectTabDaily:
            dashboardWindow_.FlushNotesIfDirty();
            config_.dashboardTab = model::DashboardTab::Daily;
            CheckAndRunDailyRefresh(false);
            RebuildDailyViewCache();
            changed = true;
            break;
        case ui::DashboardAction::SelectTabScratchpad:
            dashboardWindow_.FlushNotesIfDirty();
            config_.dashboardTab = model::DashboardTab::Scratchpad;
            changed              = true;
            break;
        case ui::DashboardAction::SelectTabNotes:
            config_.dashboardTab = model::DashboardTab::Notes;
            EnsureActiveNoteLoaded(false);
            changed = true;
            break;
        case ui::DashboardAction::NotesNewPage:
            OnNotesAction(ui::NotesAction::NewPage, 0);
            return;
        case ui::DashboardAction::SelectTabSettings:
            dashboardWindow_.FlushNotesIfDirty();
            config_.dashboardTab = model::DashboardTab::Settings;
            changed              = true;
            break;
        case ui::DashboardAction::TodoClearCompleted:
            if (todoStore_.ClearCompleted() > 0) {
                RefreshAllViews();
            }
            return;
        case ui::DashboardAction::TodoToggleItem:
            if (todoStore_.ToggleTask(itemId)) {
                SyncDailyStatusForTodo(itemId);
                RefreshAllViews();
            }
            return;
        case ui::DashboardAction::TodoDeleteItem:
            if (todoStore_.DeleteTask(itemId)) {
                RefreshAllViews();
            }
            return;
        case ui::DashboardAction::WidgetEnableOn:
            config_.widgetEnabled = true;
            changed               = true;
            break;
        case ui::DashboardAction::WidgetEnableOff:
            config_.widgetEnabled = false;
            changed               = true;
            break;
        case ui::DashboardAction::WidgetThemeAuto:
            config_.widgetTheme = model::WidgetThemeMode::Auto;
            changed             = true;
            break;
        case ui::DashboardAction::WidgetThemeDark:
            config_.widgetTheme = model::WidgetThemeMode::Dark;
            changed             = true;
            break;
        case ui::DashboardAction::WidgetThemeLight:
            config_.widgetTheme = model::WidgetThemeMode::Light;
            changed             = true;
            break;
        case ui::DashboardAction::WidgetLockStatic:
            config_.widgetLocked = true;
            changed              = true;
            break;
        case ui::DashboardAction::WidgetUnlockDrag:
            config_.widgetLocked = false;
            changed              = true;
            break;
        case ui::DashboardAction::WidgetResetPosition:
            config_.widgetPosX = constants::kUnsetWindowCoord;
            config_.widgetPosY = constants::kUnsetWindowCoord;
            changed            = true;
            break;
        case ui::DashboardAction::WidgetLayerDesktop:
            config_.widgetTopmost = false;
            changed               = true;
            break;
        case ui::DashboardAction::WidgetLayerTopmost:
            config_.widgetTopmost = true;
            changed               = true;
            break;
        case ui::DashboardAction::WidgetOpacity75:
            config_.widgetOpacityPct = 75;
            changed                  = true;
            break;
        case ui::DashboardAction::WidgetOpacity85:
            config_.widgetOpacityPct = 85;
            changed                  = true;
            break;
        case ui::DashboardAction::WidgetOpacity95:
            config_.widgetOpacityPct = 95;
            changed                  = true;
            break;
        case ui::DashboardAction::WidgetOpacity100:
            config_.widgetOpacityPct = 100;
            changed                  = true;
            break;
        case ui::DashboardAction::WidgetSizeCompact:
            config_.widgetSize = model::WidgetSizePreset::Compact;
            changed            = true;
            break;
        case ui::DashboardAction::WidgetSizeMedium:
            config_.widgetSize = model::WidgetSizePreset::Medium;
            changed            = true;
            break;
        case ui::DashboardAction::WidgetSizeLarge:
            config_.widgetSize = model::WidgetSizePreset::Large;
            changed            = true;
            break;
        case ui::DashboardAction::WidgetFilterPending:
            config_.widgetShowCompleted = false;
            changed                     = true;
            break;
        case ui::DashboardAction::WidgetFilterAll:
            config_.widgetShowCompleted = true;
            changed                     = true;
            break;
        case ui::DashboardAction::NotesAutoSaveOn:
            config_.notesAutoSave = true;
            changed               = true;
            break;
        case ui::DashboardAction::NotesAutoSaveOff:
            config_.notesAutoSave = false;
            changed               = true;
            break;
        case ui::DashboardAction::NotesWordWrapOn:
            config_.notesWordWrap = true;
            changed               = true;
            break;
        case ui::DashboardAction::NotesWordWrapOff:
            config_.notesWordWrap = false;
            changed               = true;
            break;
        case ui::DashboardAction::NotesFontSegoe:
            config_.notesMonospace = false;
            changed                = true;
            break;
        case ui::DashboardAction::NotesFontMono:
            config_.notesMonospace = true;
            changed                = true;
            break;
        case ui::DashboardAction::NotesFontSize9:
            config_.notesFontSizePt = 9;
            changed                 = true;
            break;
        case ui::DashboardAction::NotesFontSize10:
            config_.notesFontSizePt = 10;
            changed                 = true;
            break;
        case ui::DashboardAction::NotesFontSize12:
            config_.notesFontSizePt = 12;
            changed                 = true;
            break;
        case ui::DashboardAction::NotesMarkdownOn:
            config_.notesMarkdown = true;
            changed               = true;
            break;
        case ui::DashboardAction::NotesMarkdownOff:
            config_.notesMarkdown = false;
            changed               = true;
            break;
        case ui::DashboardAction::Exit:
            RequestGracefulExit();
            return;
        default:
            return;
    }

    if (changed) {
        config_ = config::ConfigManager::Sanitize(config_);
        SaveConfigIfDirty();
        RefreshAllViews();
    }
}

void AppController::OnTrayCommand(UINT commandId) {
    const CommandOutcome out = ReduceTrayCommand(commandId, config_);
    if (out.requestExit) {
        RequestGracefulExit();
        return;
    }
    if (out.openDashboard) {
        OpenDashboard(model::DashboardTab::Tasks);
        return;
    }
    if (out.openDaily) {
        OpenDashboard(model::DashboardTab::Daily);
        return;
    }
    if (out.openScratchpad) {
        OpenDashboard(model::DashboardTab::Scratchpad);
        return;
    }
    if (out.openNotes) {
        OpenDashboard(model::DashboardTab::Notes);
        return;
    }
    if (out.openSettings) {
        OpenDashboard(model::DashboardTab::Settings);
        return;
    }
    if (out.configChanged) {
        SaveConfigIfDirty();
        RefreshAllViews();
    }
}

void AppController::OnDisplayOrThemeChanged() {
    systemTheme_ = DetectSystemTheme();
    RefreshAllViews();
}

void AppController::OnTaskbarCreated() {
    trayIconAdded_ = false;
    AddTrayIcon();
    desktopWidget_.RebindDesktopOwner();
}

void AppController::RequestGracefulExit() {
    if (exiting_) {
        return;
    }
    exiting_ = true;
    dashboardWindow_.FlushNotesIfDirty();
    SaveConfigIfDirty();
    RemoveTrayIcon();
    desktopWidget_.Shutdown();
    dashboardWindow_.Shutdown();
    if (sentinelHwnd_ != nullptr && IsWindow(sentinelHwnd_)) {
        KillTimer(sentinelHwnd_, kTimerDailyCheck);
        DestroyWindow(sentinelHwnd_);
        sentinelHwnd_ = nullptr;
    }
    PostQuitMessage(0);
}

int AppController::Run(HINSTANCE instance, int /*showCmd*/) {
    instance_ = instance;
    EnablePerMonitorV2Dpi();

    if (!AcquireSingleInstanceMutex()) {
        return 0;
    }

    config_            = configManager_.Load();
    lastSavedConfig_   = config_;
    systemTheme_       = DetectSystemTheme();
    taskbarCreatedMsg_ = RegisterWindowMessageW(constants::kTaskbarCreatedMsg);

    todoStore_.Load();
    dailyScheduler_.Load();
    CheckAndRunDailyRefresh(false);
    RebuildDailyViewCache();
    notesStore_.Load();
    RebuildFilteredNotes();

    if (!RegisterSentinelClass(instance) || !CreateSentinelWindow(instance)) {
        ReleaseSingleInstanceMutex();
        return 1;
    }

    SetTimer(sentinelHwnd_, kTimerDailyCheck, kDailyCheckIntervalMs, nullptr);
    AddTrayIcon();

    desktopWidget_.Initialize(
        instance,
        [this](ui::DesktopNotesAction act, uint64_t id) { OnDesktopNotesAction(act, id); },
        [this](int x, int y) { OnDesktopNotesMoved(x, y); },
        [this](const std::wstring& txt) { OnWidgetScratchpadChanged(txt); },
        [this](const std::wstring& txt) { OnTodoAdded(txt); });

    dashboardWindow_.Initialize(
        instance,
        [this](ui::DashboardAction act, uint64_t id) { OnDashboardAction(act, id); },
        [this](const std::wstring& txt) { OnTodoAdded(txt); },
        [this](int x, int y, int w, int h) { OnDashboardBoundsChanged(x, y, w, h); },
        [this](ui::NotesAction act, uint64_t pageId) { OnNotesAction(act, pageId); },
        [this](uint64_t pageId, const std::wstring& title, const std::wstring& body) {
            OnNotesSave(pageId, title, body);
        },
        [this](const std::wstring& q) { OnNotesSearchChanged(q); },
        [this](const std::wstring& txt) { OnDashboardScratchpadChanged(txt); },
        [this](ui::DailyViewAction act, uint64_t id, const std::wstring& dt) {
            OnDailyAction(act, id, dt);
        },
        [this](const std::wstring& txt) { OnDailyTaskAdded(txt); });

    RefreshAllViews();

    // If the homescreen widget was turned off, open the Dashboard so the user sees the app.
    if (!config_.widgetEnabled) {
        OpenDashboard(config_.dashboardTab);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SaveConfigIfDirty();
    RemoveTrayIcon();
    ReleaseSingleInstanceMutex();
    return static_cast<int>(msg.wParam);
}

LRESULT CALLBACK AppController::StaticSentinelWndProc(HWND   hwnd,
                                                      UINT   msg,
                                                      WPARAM wParam,
                                                      LPARAM lParam) {
    AppController* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self     = static_cast<AppController*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<AppController*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleSentinelMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT AppController::HandleSentinelMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (taskbarCreatedMsg_ != 0 && msg == taskbarCreatedMsg_) {
        OnTaskbarCreated();
        return 0;
    }

    switch (msg) {
        case constants::kTrayCallbackMsg:
            if (lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK) {
                OpenDashboard(config_.dashboardTab);
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                POINT pt{};
                GetCursorPos(&pt);
                ShowTrayContextMenu(pt.x, pt.y);
            }
            return 0;

        case WM_TIMER:
            if (wParam == kTimerDailyCheck) {
                if (CheckAndRunDailyRefresh(false)) {
                    RefreshAllViews();
                }
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
                if (CheckAndRunDailyRefresh(false)) {
                    RefreshAllViews();
                }
            }
            return TRUE;

        case WM_TIMECHANGE:
            if (CheckAndRunDailyRefresh(false)) {
                RefreshAllViews();
            }
            return 0;

        case WM_SETTINGCHANGE:
        case WM_DISPLAYCHANGE:
            OnDisplayOrThemeChanged();
            return 0;

        case WM_QUERYENDSESSION:
            return TRUE;

        case WM_ENDSESSION:
            if (wParam != FALSE) {
                dashboardWindow_.FlushNotesIfDirty();
                SaveConfigIfDirty();
            }
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace tasknotes::app
