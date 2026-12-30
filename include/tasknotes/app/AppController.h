#pragma once

#include "tasknotes/config/ConfigManager.h"
#include "tasknotes/core/Constants.h"
#include "tasknotes/model/Types.h"
#include "tasknotes/notes/NotesStore.h"
#include "tasknotes/todo/TodoStore.h"
#include "tasknotes/ui/DashboardWindow.h"
#include "tasknotes/ui/DesktopNotesWidget.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tasknotes::app {

struct CommandOutcome {
    bool configChanged   = false;
    bool openDashboard   = false;
    bool openScratchpad  = false;
    bool openNotes       = false;
    bool openSettings    = false;
    bool resetWidgetPos  = false;
    bool requestExit     = false;
};

// Top-level coordinator for TaskNotes: enforces single-instance mutex, owns the hidden sentinel
// window (for System Tray, TaskbarCreated recovery, and theme/display broadcasts), the permanent
// Desktop Homescreen Tasks widget, and the standalone Sidebar Dashboard.
class AppController {
public:
    explicit AppController(std::wstring          mutexName     = constants::kMutexName,
                           config::ConfigManager configManager = config::ConfigManager{});
    ~AppController();

    AppController(const AppController&) = delete;
    AppController& operator=(const AppController&) = delete;

    int  Run(HINSTANCE instance, int showCmd);
    bool AcquireSingleInstanceMutex();
    void ReleaseSingleInstanceMutex() noexcept;

    // Pure static helper for unit testing state transitions:
    static CommandOutcome     ReduceTrayCommand(UINT                      commandId,
                                                model::UserConfiguration& config) noexcept;
    static model::SystemTheme DetectSystemTheme() noexcept;

private:
    bool RegisterSentinelClass(HINSTANCE instance) const;
    bool CreateSentinelWindow(HINSTANCE instance);
    void AddTrayIcon();
    void RemoveTrayIcon() noexcept;
    void ShowTrayContextMenu(int screenX, int screenY);

    void                      SaveConfigIfDirty();
    ui::DesktopNotesViewModel BuildDesktopNotesViewModel() const noexcept;
    ui::DashboardViewModel    BuildDashboardViewModel() const noexcept;
    ui::DashboardBounds       BuildDashboardBounds() const noexcept;
    void                      RefreshAllViews();
    void                      OpenDashboard(model::DashboardTab tab);

    void OnDesktopNotesAction(ui::DesktopNotesAction action, uint64_t itemId);
    void OnDesktopNotesMoved(int x, int y);
    void OnWidgetScratchpadChanged(const std::wstring& text);
    void OnDashboardScratchpadChanged(const std::wstring& text);
    void OnDashboardAction(ui::DashboardAction action, uint64_t itemId);
    void OnTodoAdded(const std::wstring& text);
    void OnDashboardBoundsChanged(int x, int y, int width, int height);
    void OnNotesAction(ui::NotesAction action, uint64_t pageId);
    void OnNotesSave(uint64_t pageId, const std::wstring& title, const std::wstring& body);
    void OnNotesSearchChanged(const std::wstring& query);
    void RebuildFilteredNotes();
    void EnsureActiveNoteLoaded(bool focusTitle = false);
    void OnTrayCommand(UINT commandId);
    void OnDisplayOrThemeChanged();
    void OnTaskbarCreated();
    void RequestGracefulExit();

    static LRESULT CALLBACK StaticSentinelWndProc(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam);
    LRESULT                 HandleSentinelMessage(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam);

    std::wstring mutexName_;
    HINSTANCE    instance_            = nullptr;
    HANDLE       singleInstanceMutex_ = nullptr;
    HWND         sentinelHwnd_        = nullptr;
    UINT         taskbarCreatedMsg_   = 0;
    bool         trayIconAdded_       = false;
    bool         exiting_             = false;

    model::UserConfiguration config_{};
    model::UserConfiguration lastSavedConfig_{};
    model::SystemTheme       systemTheme_ = model::SystemTheme::Dark;

    config::ConfigManager            configManager_;
    todo::TodoStore                  todoStore_{};
    notes::NotesStore                notesStore_{};
    std::wstring                     notesSearchQuery_{};
    std::vector<notes::NotePageMeta> filteredNotes_{};
    ui::WidgetViewMode               widgetViewMode_    = ui::WidgetViewMode::Tasks;
    std::wstring                     scratchpadBuffer_{};
    bool                             syncingScratchpad_ = false;
    ui::DesktopNotesWidget           desktopWidget_{};
    ui::DashboardWindow              dashboardWindow_{};
};

} // namespace tasknotes::app
