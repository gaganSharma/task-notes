#pragma once

#include "tasknotes/model/Types.h"
#include "tasknotes/todo/TodoStore.h"
#include "tasknotes/ui/NotesEditorControl.h"
#include "tasknotes/ui/ScrollHelper.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tasknotes::ui {

enum class WidgetViewMode : uint32_t {
    Tasks      = 0,
    Scratchpad = 1
};

enum class DesktopNotesAction {
    None = 0,
    ToggleItem,
    OpenDashboard,
    CreateNewTask,
    AcceptTaskInput,
    CreateNewNote,
    ToggleScratchpadMode,
    ClearScratchpad
};

struct DesktopNotesHitResult {
    DesktopNotesAction action = DesktopNotesAction::None;
    uint64_t           itemId = 0;
};

struct DesktopNotesSizePx {
    int width  = constants::kNotesMediumW;
    int height = constants::kNotesMediumH;
};

struct DesktopNotesPalette {
    COLORREF background    = RGB(32, 32, 32);
    COLORREF cardBg        = RGB(43, 43, 43);
    COLORREF cardBorder    = RGB(58, 58, 58);
    COLORREF inputBg       = RGB(38, 38, 42);
    COLORREF windowBorder  = RGB(68, 68, 68);
    COLORREF headerDivider = RGB(56, 56, 56);
    COLORREF textPrimary   = RGB(245, 245, 245);
    COLORREF textSecondary = RGB(166, 166, 166);
    COLORREF accent        = RGB(96, 205, 255);
    COLORREF accentText    = RGB(20, 20, 20);
    COLORREF buttonBg      = RGB(52, 52, 52);
    COLORREF buttonHover   = RGB(68, 68, 68);
    COLORREF acceptBg      = RGB(16, 124, 65);
    COLORREF acceptHover   = RGB(24, 152, 82);
    COLORREF dangerHover   = RGB(180, 48, 48);
    COLORREF scrollTrack   = RGB(48, 48, 48);
    COLORREF scrollThumb   = RGB(106, 106, 106);
};

struct DesktopNoteRowRects {
    uint64_t itemId    = 0;
    RECT     rowRect   = {0, 0, 0, 0};
    RECT     checkRect = {0, 0, 0, 0};
    RECT     textRect  = {0, 0, 0, 0};
};

struct DesktopNotesLayout {
    RECT headerRect          = {0, 0, 0, 0};
    RECT titleRect           = {0, 0, 0, 0};
    RECT badgeRect           = {0, 0, 0, 0};
    RECT openDashboardBtn    = {0, 0, 0, 0};
    RECT listRect            = {0, 0, 0, 0};
    RECT sidebarRect         = {0, 0, 0, 0};
    int  sidebarDividerX     = 0;
    RECT btnNewTask          = {0, 0, 0, 0};
    RECT btnNewNote          = {0, 0, 0, 0};
    RECT btnToggleScratchpad = {0, 0, 0, 0};
    RECT btnClearScratchpad  = {0, 0, 0, 0};
    RECT scratchpadBoxRect   = {0, 0, 0, 0};
    RECT scratchpadCtrlRect  = {0, 0, 0, 0};
    RECT taskInputBox        = {0, 0, 0, 0};
    RECT taskEditRect        = {0, 0, 0, 0};
    RECT taskAcceptBtn       = {0, 0, 0, 0};
};

struct DesktopNotesViewModel {
    const std::vector<todo::TodoItem>* items                = nullptr;
    WidgetViewMode                     viewMode             = WidgetViewMode::Tasks;
    bool                               scratchpadHasContent = false;
    bool                               taskInputVisible     = false;
    int                                taskInputLines       = 1;
    model::SystemTheme                 systemTheme          = model::SystemTheme::Dark;
    model::WidgetThemeMode             themeMode     = model::WidgetThemeMode::Auto;
    model::WidgetSizePreset            sizePreset    = model::WidgetSizePreset::Medium;
    bool                               locked        = true;
    bool                               topmost       = false;
    bool                               showCompleted = false;
    bool                               notesWordWrap  = true;
    bool                               notesMonospace = false;
    uint8_t                            notesFontSizePt = constants::kDefaultNotesFontPt;
    uint8_t                            opacityPct        = constants::kDefaultOpacityPct;
    int                                dpiScale          = constants::kBaseDpi;
    int                                scrollOffset      = 0;
    bool                               scrollbarHovered  = false;
    bool                               scrollbarDragging = false;
    DesktopNotesHitResult              hovered{};
};

// Permanent Windows 11-themed static Desktop Homescreen Tasks & Notes widget.
// Renders with DWM rounded corners, Fluent Dark/Light palettes, configurable opacity,
// Progman-owned desktop-layer pinning (immune to Win+D), locked/unlocked drag support,
// wrapped multi-line notes, and direct interactive checkboxes synced with TodoStore.
class DesktopNotesWidget {
public:
    static constexpr UINT kCtrlIdScratchpad = 4005;
    static constexpr UINT kCtrlIdTaskInput  = 4006;

    using ActionCallback            = std::function<void(DesktopNotesAction, uint64_t)>;
    using PositionCallback          = std::function<void(int x, int y)>;
    using ScratchpadChangedCallback = std::function<void(const std::wstring&)>;
    using TodoAddCallback           = std::function<void(const std::wstring&)>;

    DesktopNotesWidget() = default;
    ~DesktopNotesWidget();

    DesktopNotesWidget(const DesktopNotesWidget&) = delete;
    DesktopNotesWidget& operator=(const DesktopNotesWidget&) = delete;

    bool Initialize(HINSTANCE                 instance,
                    ActionCallback            onAction,
                    PositionCallback          onPositionChanged   = {},
                    ScratchpadChangedCallback onScratchpadChanged = {},
                    TodoAddCallback           onTodoAdd           = {});
    void Shutdown() noexcept;

    // Shows or hides the widget and applies placement, Z-order layer, theme, and opacity.
    void ApplyState(bool                         visible,
                    int                          desiredX,
                    int                          desiredY,
                    const DesktopNotesViewModel& viewModel);

    // Collapsible inline New Task input field (appears on demand, collapses on submit/Esc/blur).
    void ShowTaskInput();
    void HideTaskInput(bool clearText = true);
    void ToggleTaskInput();
    bool IsTaskInputVisible() const noexcept;
    void CommitTaskInput();

    // In-memory Scratchpad editor accessors (never written to disk).
    void         SetScratchpadText(const std::wstring& lfText);
    std::wstring GetScratchpadText() const;
    void         FocusScratchpad() const;

    // Re-binds Progman desktop ownership after an explorer.exe restart.
    void RebindDesktopOwner();

    bool IsVisible() const noexcept;
    HWND GetHwnd() const noexcept;

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                          targetDc,
                   int                          width,
                   int                          height,
                   const DesktopNotesViewModel& viewModel);

    // Pure static helpers (100% unit-testable without live windows):
    static model::SystemTheme               ResolveEffectiveTheme(model::WidgetThemeMode mode,
                                                                  model::SystemTheme     systemTheme) noexcept;
    static DesktopNotesPalette              GetPaletteForTheme(model::SystemTheme theme) noexcept;
    static DesktopNotesSizePx               ComputeSizePx(model::WidgetSizePreset preset, int dpi) noexcept;
    static RECT                             ComputeWidgetRect(int                     desiredX,
                                                              int                     desiredY,
                                                              model::WidgetSizePreset preset,
                                                              const RECT&             workArea,
                                                              int                     dpi) noexcept;
    static DesktopNotesLayout               ComputeLayout(int  width,
                                                          int  height,
                                                          int  dpi,
                                                          bool taskInputVisible = false,
                                                          int  taskInputLines   = 1) noexcept;
    static std::vector<const todo::TodoItem*> FilterItems(const std::vector<todo::TodoItem>& items,
                                                          bool                               showCompleted);
    static std::vector<DesktopNoteRowRects> ComputeNoteRows(const RECT&                              listRect,
                                                            const std::vector<const todo::TodoItem*>& visibleItems,
                                                            int                                      scrollOffset,
                                                            int                                      dpi,
                                                            int*                                     outTotalHeight = nullptr);
    static DesktopNotesHitResult            HitTest(int                                     x,
                                                    int                                     y,
                                                    const DesktopNotesLayout&               layout,
                                                    const std::vector<DesktopNoteRowRects>& rows,
                                                    WidgetViewMode                          viewMode         = WidgetViewMode::Tasks,
                                                    bool                                    taskInputVisible = false) noexcept;
    static const wchar_t*                   GetTooltipForAction(DesktopNotesAction action,
                                                                WidgetViewMode     viewMode,
                                                                bool               taskInputVisible = false) noexcept;
    static uint8_t                          OpacityPercentToAlpha(uint8_t opacityPct) noexcept;

private:
    void ApplyDwmAndLayerStyle(model::SystemTheme effectiveTheme, uint8_t opacityPct);
    void ApplyWindowLayerOwner(bool topmost);
    void ApplyActivationStyle(bool allowActivate);
    void SyncScratchpadEditor();
    void SyncTaskInputControl();
    void SyncTaskInputLines();
    void EnsureTaskInputBrush(COLORREF bgColor);
    void DestroyTaskInputBrush() noexcept;
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void RecalculateLayout();
    void UpdateHover(int x, int y);
    void HandleWheelRaw(int rawWheelDelta);
    void ScrollByPixelsDirect(int deltaPx);
    void StartSmoothScrollTimer();
    void StopSmoothScrollTimer() noexcept;
    void EndScrollbarDrag() noexcept;
    void ScheduleTooltip(DesktopNotesAction action);
    void ShowTooltipForAction(DesktopNotesAction action);
    void HideTooltip() noexcept;
    void DestroyTooltipWindow() noexcept;
    bool HandleGesture(LPARAM lParam);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK StaticTooltipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK TaskEditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE                        instance_          = nullptr;
    HWND                             hwnd_              = nullptr;
    HWND                             taskEditHwnd_      = nullptr;
    WNDPROC                          origTaskEditProc_  = nullptr;
    HWND                             tooltipHwnd_       = nullptr;
    std::wstring                     tooltipText_{};
    DesktopNotesAction               pendingTipAction_  = DesktopNotesAction::None;
    bool                             tooltipTimerActive_ = false;
    bool                             tooltipVisible_    = false;
    ActionCallback                   onAction_{};
    PositionCallback                 onPositionChanged_{};
    ScratchpadChangedCallback        onScratchpadChanged_{};
    TodoAddCallback                  onTodoAdd_{};
    NotesEditorControl               scratchpadEditor_{};
    DesktopNotesViewModel            viewModel_{};
    DesktopNotesLayout               layout_{};
    std::vector<DesktopNoteRowRects> noteRows_{};
    int                              totalContentH_     = 0;
    ScrollState                      scroll_{};
    ScrollbarMetrics                 scrollbar_{};
    bool                             scrollTimerActive_ = false;
    DesktopNotesHitResult            pressedHit_{};
    bool                             panGestureActive_  = false;
    int                              lastPanY_          = 0;
    bool                             visible_           = false;
    bool                             trackingMouse_      = false;
    bool                             appliedTopmost_     = false;
    bool                             appliedActivatable_ = false;
    bool                             taskInputVisible_   = false;
    int                              taskInputLines_     = 1;
    bool                             taskEditShown_      = false;
    RECT                             lastTaskEditRect_   = {0, 0, 0, 0};
    HFONT                            lastTaskEditFont_   = nullptr;
    HBRUSH                           taskInputBrush_     = nullptr;
    COLORREF                         taskInputBrushClr_  = CLR_INVALID;
    int                              fontDpi_        = 0;
    HFONT                            titleFont_      = nullptr;
    HFONT                            itemFont_       = nullptr;
    HFONT                            strikeFont_     = nullptr;
    HFONT                            smallFont_      = nullptr;
    HFONT                            buttonFont_     = nullptr;
    HFONT                            iconFont_       = nullptr;
};

} // namespace tasknotes::ui
