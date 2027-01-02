#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"
#include "tasknotes/model/Types.h"
#include "tasknotes/schedule/DailyScheduler.h"
#include "tasknotes/ui/ScrollHelper.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tasknotes::ui {

enum class DailySubView {
    Scheduled = 0,
    History   = 1
};

enum class DailyViewAction {
    None = 0,
    ShowScheduled,
    ShowHistory,
    RefreshToday,
    AddScheduledTask,
    ToggleScheduledTask,
    DeleteScheduledTask,
    HoverScheduledRow,
    PrevDate,
    NextDate,
    SelectToday,
    SelectSummaryDate
};

struct DailyViewHitResult {
    DailyViewAction action       = DailyViewAction::None;
    uint64_t        itemId       = 0;
    size_t          summaryIndex = 0;
};

struct DailySchedulePalette {
    COLORREF background    = RGB(32, 32, 34);
    COLORREF cardBg        = RGB(43, 43, 46);
    COLORREF cardBorder    = RGB(60, 60, 66);
    COLORREF inputBg       = RGB(38, 38, 42);
    COLORREF textPrimary   = RGB(246, 246, 248);
    COLORREF textSecondary = RGB(168, 170, 176);
    COLORREF accent        = RGB(96, 205, 255);
    COLORREF buttonBg      = RGB(52, 52, 56);
    COLORREF buttonHover   = RGB(68, 68, 74);
    COLORREF buttonActive  = RGB(0, 103, 192);
    COLORREF activeText    = RGB(255, 255, 255);
    COLORREF acceptBg      = RGB(16, 124, 65);
    COLORREF acceptHover   = RGB(24, 152, 82);
    COLORREF dangerHover   = RGB(180, 48, 48);
    COLORREF successBg     = RGB(24, 78, 48);
    COLORREF successBorder = RGB(42, 136, 80);
    COLORREF successText   = RGB(132, 232, 168);
    COLORREF pausedBg      = RGB(58, 58, 64);
    COLORREF pausedText    = RGB(168, 170, 176);
    COLORREF pendingBg     = RGB(64, 56, 36);
    COLORREF pendingBorder = RGB(128, 104, 48);
    COLORREF pendingText   = RGB(240, 204, 112);
    COLORREF barTrack      = RGB(62, 62, 68);
};

struct DailyScheduledRowRects {
    uint64_t scheduleId = 0;
    RECT     rowRect    = {0, 0, 0, 0};
    RECT     toggleBtn  = {0, 0, 0, 0};
    RECT     textRect   = {0, 0, 0, 0};
    RECT     badgeRect  = {0, 0, 0, 0};
    RECT     deleteBtn  = {0, 0, 0, 0};
};

struct DailyHistoryRowRects {
    uint64_t scheduleId  = 0;
    size_t   recordIndex = 0;
    RECT     rowRect     = {0, 0, 0, 0};
    RECT     textRect    = {0, 0, 0, 0};
    RECT     statusBadge = {0, 0, 0, 0};
};

struct DailySummaryPillRects {
    size_t summaryIndex = 0;
    RECT   pillRect     = {0, 0, 0, 0};
};

struct DailyScheduleLayout {
    RECT paneRect        = {0, 0, 0, 0};
    RECT headerRect      = {0, 0, 0, 0};
    RECT refreshTodayBtn = {0, 0, 0, 0};
    RECT subScheduledBtn = {0, 0, 0, 0};
    RECT subHistoryBtn   = {0, 0, 0, 0};

    // Scheduled sub-view
    RECT scheduledListRect = {0, 0, 0, 0};
    RECT inputBoxRect      = {0, 0, 0, 0};
    RECT inputEditRect     = {0, 0, 0, 0};
    RECT acceptBtn         = {0, 0, 0, 0};

    // History sub-view
    RECT dateNavBarRect   = {0, 0, 0, 0};
    RECT prevDateBtn      = {0, 0, 0, 0};
    RECT dateLabelRect    = {0, 0, 0, 0};
    RECT nextDateBtn      = {0, 0, 0, 0};
    RECT todayBtn         = {0, 0, 0, 0};
    RECT summaryStripRect = {0, 0, 0, 0};
    RECT historyListRect  = {0, 0, 0, 0};
};

struct DailyScheduleViewModel {
    DailySubView                                     subView           = DailySubView::Scheduled;
    const std::vector<schedule::DailyScheduledTask>* scheduledTasks    = nullptr;
    const std::vector<schedule::DailyTaskStats>*     scheduledStats    = nullptr;
    const std::vector<schedule::DailyTaskRecord>*    historyRecords    = nullptr;
    const std::vector<schedule::DailyDaySummary>*    recentSummaries   = nullptr;
    std::wstring                                     todayYmd;
    std::wstring                                     selectedDateYmd;
    bool                                             canGoPrevDate     = false;
    bool                                             canGoNextDate     = false;
    model::SystemTheme                               systemTheme       = model::SystemTheme::Dark;
    int                                              dpiScale          = constants::kBaseDpi;
    int                                              inputLines        = 1;
    int                                              listScroll        = 0;
    bool                                             scrollbarHovered  = false;
    bool                                             scrollbarDragging = false;
    DailyViewHitResult                               hovered{};
};

// Dedicated Dashboard view for managing Auto Daily Scheduler recurring tasks
// and browsing daily completed / uncompleted history records.
class DailyScheduleView {
public:
    static constexpr UINT     kCtrlIdInput = 4011;
    static constexpr UINT_PTR kTimerScroll = 103;

    using ActionCallback  = std::function<void(DailyViewAction action,
                                               uint64_t        itemId,
                                               const std::wstring& dateYmd)>;
    using AddTaskCallback = std::function<void(const std::wstring& text)>;

    DailyScheduleView() = default;
    ~DailyScheduleView();

    DailyScheduleView(const DailyScheduleView&) = delete;
    DailyScheduleView& operator=(const DailyScheduleView&) = delete;

    bool Initialize(HWND            hostHwnd,
                    HINSTANCE       instance,
                    ActionCallback  onAction  = {},
                    AddTaskCallback onAddTask = {});
    void Shutdown() noexcept;

    // Syncs view model, pane bounds, child input visibility, and scroll state.
    void UpdateView(const DailyScheduleViewModel& viewModel,
                    const RECT&                   paneBounds,
                    bool                          visible);

    void FocusInput() const;
    void ClearInput();

    int                       ListScroll() const noexcept;
    bool                      ScrollbarHovered() const noexcept;
    bool                      ScrollbarDragging() const noexcept;
    int                       InputLines() const noexcept;
    const DailyViewHitResult& Hovered() const noexcept;

    // Host window message forwarding hooks.
    bool HandleCommand(WPARAM wParam, LPARAM lParam);
    bool HandleTimer(WPARAM timerId);
    bool HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush);
    bool HandleLButtonDown(int x, int y);
    bool HandleMouseMove(int x, int y, WPARAM wParam = 0);
    void HandleMouseLeave();
    bool HandleMouseWheel(int x, int y, int rawWheelDelta);
    bool HandleLButtonUp(int x, int y);
    void HandleCaptureLost();

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                           targetDc,
                   const RECT&                   paneBounds,
                   bool                          visible,
                   const DailyScheduleViewModel& viewModel);

    // Pure static helpers (100% unit-testable without live windows):
    static DailySchedulePalette                GetPaletteForTheme(model::SystemTheme theme) noexcept;
    static DailyScheduleLayout                 ComputeLayout(const RECT&  paneBounds,
                                                             int          dpi,
                                                             DailySubView subView,
                                                             int          inputLines = 1) noexcept;
    static std::vector<DailyScheduledRowRects> ComputeScheduledRows(
        const RECT&                                     listRect,
        const std::vector<schedule::DailyScheduledTask>& tasks,
        int                                             scrollOffset,
        int                                             dpi,
        int*                                            outTotalHeight = nullptr);
    static std::vector<DailyHistoryRowRects> ComputeHistoryRows(
        const RECT&                                   listRect,
        const std::vector<schedule::DailyTaskRecord>& records,
        int                                           scrollOffset,
        int                                           dpi,
        int*                                          outTotalHeight = nullptr);
    static std::vector<DailySummaryPillRects> ComputeSummaryPills(
        const RECT&                                   stripRect,
        const std::vector<schedule::DailyDaySummary>& summariesNewestFirst,
        int                                           dpi);
    static DailyViewHitResult HitTest(int                                       x,
                                      int                                       y,
                                      DailySubView                              subView,
                                      bool                                      visible,
                                      const DailyScheduleLayout&                layout,
                                      const std::vector<DailyScheduledRowRects>& scheduledRows,
                                      const std::vector<DailySummaryPillRects>&  summaryPills,
                                      bool                                      canGoPrevDate,
                                      bool                                      canGoNextDate) noexcept;

private:
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void EnsureInputBrush(COLORREF bgColor);
    void DestroyInputBrush() noexcept;
    void RecalculateLayout();
    void SyncChildControls();
    void SyncInputLines();
    void CommitInput();
    RECT ComputeActiveListViewport(int dpi) const noexcept;
    void StartScrollTimer();
    void StopScrollTimer() noexcept;
    void EndScrollbarDrag() noexcept;

    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND            hostHwnd_     = nullptr;
    HINSTANCE       instance_     = nullptr;
    HWND            editHwnd_     = nullptr;
    WNDPROC         origEditProc_ = nullptr;
    ActionCallback  onAction_{};
    AddTaskCallback onAddTask_{};

    DailyScheduleViewModel              viewModel_{};
    RECT                                paneBounds_        = {0, 0, 0, 0};
    DailyScheduleLayout                 layout_{};
    std::vector<DailyScheduledRowRects> scheduledRows_{};
    std::vector<DailyHistoryRowRects>   historyRows_{};
    std::vector<DailySummaryPillRects>  summaryPills_{};
    ScrollState                         listScroll_{};
    ScrollbarMetrics                    listScrollbar_{};
    int                                 listTotalHeight_   = 0;
    int                                 inputLines_        = 1;
    bool                                scrollTimerActive_ = false;
    bool                                visible_           = false;

    int      fontDpi_         = 0;
    HFONT    titleFont_       = nullptr;
    HFONT    labelFont_       = nullptr;
    HFONT    smallFont_       = nullptr;
    HFONT    tinyFont_        = nullptr;
    HBRUSH   inputBrush_      = nullptr;
    COLORREF inputBrushColor_ = CLR_INVALID;

    bool  editVisible_  = false;
    RECT  lastEditRect_ = {0, 0, 0, 0};
    HFONT lastEditFont_ = nullptr;
};

} // namespace tasknotes::ui
