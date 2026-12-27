#pragma once

#include "tasknotes/model/Types.h"
#include "tasknotes/todo/TodoStore.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tasknotes::ui {

enum class DashboardAction {
    None = 0,
    SelectTabTasks,
    SelectTabSettings,
    TodoAcceptInput,
    TodoClearCompleted,
    TodoToggleItem,
    TodoDeleteItem,
    WidgetEnableOn,
    WidgetEnableOff,
    WidgetThemeAuto,
    WidgetThemeDark,
    WidgetThemeLight,
    WidgetLockStatic,
    WidgetUnlockDrag,
    WidgetResetPosition,
    WidgetLayerDesktop,
    WidgetLayerTopmost,
    WidgetOpacity75,
    WidgetOpacity85,
    WidgetOpacity95,
    WidgetOpacity100,
    WidgetSizeCompact,
    WidgetSizeMedium,
    WidgetSizeLarge,
    WidgetFilterPending,
    WidgetFilterAll,
    Exit
};

struct DashboardHitResult {
    DashboardAction action = DashboardAction::None;
    uint64_t        itemId = 0;
};

struct DashboardBounds {
    int x      = constants::kUnsetWindowCoord;
    int y      = constants::kUnsetWindowCoord;
    int width  = constants::kDefaultDashboardWidth;
    int height = constants::kDefaultDashboardHeight;
};

struct DashboardPalette {
    COLORREF background        = RGB(32, 32, 32);
    COLORREF sidebarBackground = RGB(24, 24, 24);
    COLORREF cardBackground    = RGB(44, 44, 44);
    COLORREF cardBorder        = RGB(64, 64, 64);
    COLORREF textPrimary       = RGB(248, 248, 248);
    COLORREF textSecondary     = RGB(170, 170, 170);
    COLORREF accent            = RGB(96, 205, 255);
    COLORREF buttonBg          = RGB(52, 52, 52);
    COLORREF buttonHover       = RGB(68, 68, 68);
    COLORREF buttonActive      = RGB(0, 103, 192);
    COLORREF buttonActiveTx    = RGB(255, 255, 255);
    COLORREF acceptBg          = RGB(16, 124, 65);
    COLORREF acceptHover       = RGB(24, 152, 82);
    COLORREF dangerHover       = RGB(180, 48, 48);
    COLORREF inputBg           = RGB(38, 38, 38);
};

struct DashboardTodoRowRects {
    uint64_t itemId    = 0;
    RECT     rowRect   = {0, 0, 0, 0};
    RECT     checkRect = {0, 0, 0, 0};
    RECT     textRect  = {0, 0, 0, 0};
    RECT     deleteBtn = {0, 0, 0, 0};
};

struct DashboardLayout {
    RECT sidebarRect      = {0, 0, 0, 0};
    RECT contentRect      = {0, 0, 0, 0};
    RECT sidebarTitleRect = {0, 0, 0, 0};
    RECT tabTasksBtn      = {0, 0, 0, 0};
    RECT tabSettingsBtn   = {0, 0, 0, 0};
    RECT todoClearBtn     = {0, 0, 0, 0};
    RECT exitBtn          = {0, 0, 0, 0};

    RECT headerRect    = {0, 0, 0, 0};
    RECT todoInputBox  = {0, 0, 0, 0};
    RECT todoEditRect  = {0, 0, 0, 0};
    RECT todoAcceptBtn = {0, 0, 0, 0};
    RECT todoListRect  = {0, 0, 0, 0};

    // Scrollable Settings viewport & cards
    RECT settingsViewport       = {0, 0, 0, 0};
    int  settingsTotalHeight    = 0;
    RECT cardEnabled            = {0, 0, 0, 0};
    RECT lblEnabled             = {0, 0, 0, 0};
    RECT btnEnabledOn           = {0, 0, 0, 0};
    RECT btnEnabledOff          = {0, 0, 0, 0};

    RECT cardTheme              = {0, 0, 0, 0};
    RECT lblTheme               = {0, 0, 0, 0};
    RECT btnThemeAuto           = {0, 0, 0, 0};
    RECT btnThemeDark           = {0, 0, 0, 0};
    RECT btnThemeLight          = {0, 0, 0, 0};

    RECT cardPosition           = {0, 0, 0, 0};
    RECT lblPosition            = {0, 0, 0, 0};
    RECT btnPosLocked           = {0, 0, 0, 0};
    RECT btnPosUnlocked         = {0, 0, 0, 0};
    RECT btnPosReset            = {0, 0, 0, 0};

    RECT cardLayer              = {0, 0, 0, 0};
    RECT lblLayer               = {0, 0, 0, 0};
    RECT btnLayerDesktop        = {0, 0, 0, 0};
    RECT btnLayerTopmost        = {0, 0, 0, 0};

    RECT cardOpacity            = {0, 0, 0, 0};
    RECT lblOpacity             = {0, 0, 0, 0};
    RECT btnOpacity75           = {0, 0, 0, 0};
    RECT btnOpacity85           = {0, 0, 0, 0};
    RECT btnOpacity95           = {0, 0, 0, 0};
    RECT btnOpacity100          = {0, 0, 0, 0};

    RECT cardSize               = {0, 0, 0, 0};
    RECT lblSize                = {0, 0, 0, 0};
    RECT btnSizeCompact         = {0, 0, 0, 0};
    RECT btnSizeMedium          = {0, 0, 0, 0};
    RECT btnSizeLarge           = {0, 0, 0, 0};

    RECT cardFilter             = {0, 0, 0, 0};
    RECT lblFilter              = {0, 0, 0, 0};
    RECT btnFilterPending       = {0, 0, 0, 0};
    RECT btnFilterAll           = {0, 0, 0, 0};
};

struct DashboardViewModel {
    const std::vector<todo::TodoItem>* todos          = nullptr;
    model::UserConfiguration           config{};
    model::SystemTheme                 systemTheme    = model::SystemTheme::Dark;
    int                                dpiScale       = constants::kBaseDpi;
    int                                todoScroll     = 0;
    int                                settingsScroll = 0;
    DashboardHitResult                 hovered{};
};

// Resizable Windows 11-themed Sidebar Dashboard Window (Tasks + scrollable Settings).
class DashboardWindow {
public:
    using ActionCallback        = std::function<void(DashboardAction, uint64_t)>;
    using TodoAddCallback       = std::function<void(const std::wstring&)>;
    using BoundsChangedCallback = std::function<void(int x, int y, int width, int height)>;

    DashboardWindow() = default;
    ~DashboardWindow();

    DashboardWindow(const DashboardWindow&) = delete;
    DashboardWindow& operator=(const DashboardWindow&) = delete;

    bool Initialize(HINSTANCE             instance,
                    ActionCallback        onAction,
                    TodoAddCallback       onTodoAdd       = {},
                    BoundsChangedCallback onBoundsChanged = {});
    void Shutdown() noexcept;

    bool Show(const DashboardViewModel& viewModel, const DashboardBounds& savedBounds);
    void Hide() noexcept;
    void UpdateState(const DashboardViewModel& viewModel);

    bool IsVisible() const noexcept;
    HWND GetHwnd() const noexcept;

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                       targetDc,
                   int                       width,
                   int                       height,
                   const DashboardViewModel& viewModel);

    // Pure static helpers:
    static RECT                               ComputeWindowRect(const DashboardBounds& desired,
                                                                const RECT&            workArea,
                                                                int                    dpi) noexcept;
    static DashboardLayout                    ComputeLayout(int                 width,
                                                            int                 height,
                                                            int                 dpi,
                                                            model::DashboardTab activeTab,
                                                            int                 settingsScroll = 0) noexcept;
    static std::vector<DashboardTodoRowRects> ComputeTodoRows(const RECT&                        listRect,
                                                              const std::vector<todo::TodoItem>& items,
                                                              int                                scrollOffset,
                                                              int                                dpi);
    static DashboardHitResult                 HitTest(int                                       x,
                                                      int                                       y,
                                                      model::DashboardTab                       activeTab,
                                                      const DashboardLayout&                    layout,
                                                      const std::vector<DashboardTodoRowRects>& todoRows = {}) noexcept;
    static DashboardPalette                   GetPaletteForTheme(model::SystemTheme theme) noexcept;

private:
    void RecalculateLayout();
    void NotifyWindowBounds();
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void EnsureInputBrush(COLORREF bgColor);
    void DestroyInputBrush() noexcept;
    void ApplyDwmAppearance(model::SystemTheme theme) const;
    void SyncEditControlVisibility();
    void CommitTodoInput();
    void UpdateHover(int x, int y);
    void ScrollCurrentView(int deltaNotches);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE                          instance_       = nullptr;
    HWND                               hwnd_           = nullptr;
    HWND                               editHwnd_       = nullptr;
    WNDPROC                            origEditProc_   = nullptr;
    ActionCallback                     onAction_{};
    TodoAddCallback                    onTodoAdd_{};
    BoundsChangedCallback              onBoundsChanged_{};
    DashboardViewModel                 viewModel_{};
    DashboardLayout                    layout_{};
    std::vector<DashboardTodoRowRects> todoRows_{};
    bool                               visible_        = false;
    bool                               trackingMouse_  = false;

    int      fontDpi_         = 0;
    HFONT    titleFont_       = nullptr;
    HFONT    labelFont_       = nullptr;
    HFONT    smallFont_       = nullptr;
    HFONT    strikeFont_      = nullptr;
    HBRUSH   inputBrush_      = nullptr;
    COLORREF inputBrushColor_ = CLR_INVALID;

    // Cached EDIT placement to avoid redundant SetWindowPos/WM_SETFONT flicker
    bool editVisible_   = false;
    RECT lastEditRect_  = {0, 0, 0, 0};
    HFONT lastEditFont_ = nullptr;
};

} // namespace tasknotes::ui
