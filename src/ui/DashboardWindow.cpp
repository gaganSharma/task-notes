#include "tasknotes/ui/DashboardWindow.h"

#include "tasknotes/core/Constants.h"
#include "resource.h"

#include <algorithm>
#include <string>

namespace tasknotes::ui {

namespace {

constexpr int   kBaseSidebarWidth = 176;
constexpr int   kBaseTodoRowH     = 36;
constexpr int   kMaxTodoChars     = 1024;
constexpr UINT  kMsgCommitTodo    = WM_APP + 10;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool PointInRect(int x, int y, const RECT& r) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

bool RectsEqual(const RECT& a, const RECT& b) noexcept {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

HFONT CreateUiFont(int pointSize, int dpi, int weight, BYTE strikeOut = FALSE) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = weight;
    lf.lfStrikeOut      = strikeOut;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void DrawRoundedPanel(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH  brush    = CreateSolidBrush(fill);
    HPEN    pen      = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen   = SelectObject(dc, pen);

    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

} // namespace

DashboardWindow::~DashboardWindow() {
    Shutdown();
}

bool DashboardWindow::Initialize(HINSTANCE             instance,
                                 ActionCallback        onAction,
                                 TodoAddCallback       onTodoAdd,
                                 BoundsChangedCallback onBoundsChanged) {
    instance_        = instance;
    onAction_        = std::move(onAction);
    onTodoAdd_       = std::move(onTodoAdd);
    onBoundsChanged_ = std::move(onBoundsChanged);

    auto* iconBig = static_cast<HICON>(LoadImageW(instance,
                                                  MAKEINTRESOURCEW(IDI_APP_ICON),
                                                  IMAGE_ICON,
                                                  GetSystemMetrics(SM_CXICON),
                                                  GetSystemMetrics(SM_CYICON),
                                                  LR_SHARED));
    auto* iconSmall = static_cast<HICON>(LoadImageW(instance,
                                                    MAKEINTRESOURCEW(IDI_APP_ICON),
                                                    IMAGE_ICON,
                                                    GetSystemMetrics(SM_CXSMICON),
                                                    GetSystemMetrics(SM_CYSMICON),
                                                    LR_SHARED));

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &DashboardWindow::StaticWndProc;
    wc.hInstance     = instance;
    wc.hIcon         = iconBig;
    wc.hIconSm       = iconSmall;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = constants::kDashboardClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    hwnd_ = CreateWindowExW(WS_EX_APPWINDOW,
                            constants::kDashboardClassName,
                            L"TaskNotes \x2014 Tasks & Settings",
                            WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            0,
                            0,
                            constants::kDefaultDashboardWidth,
                            constants::kDefaultDashboardHeight,
                            nullptr,
                            nullptr,
                            instance,
                            this);
    if (hwnd_ == nullptr) {
        return false;
    }

    if (iconBig != nullptr) {
        SendMessageW(hwnd_, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(iconBig));
    }
    if (iconSmall != nullptr) {
        SendMessageW(hwnd_, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(iconSmall));
    }

    editHwnd_ = CreateWindowExW(0,
                                L"EDIT",
                                L"",
                                WS_CHILD | ES_LEFT | ES_AUTOHSCROLL,
                                0,
                                0,
                                100,
                                22,
                                hwnd_,
                                nullptr,
                                instance,
                                nullptr);
    if (editHwnd_ != nullptr) {
        SendMessageW(editHwnd_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxTodoChars), 0);
        SetWindowLongPtrW(editHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        origEditProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(editHwnd_,
                              GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&DashboardWindow::EditSubclassProc)));
    }
    return true;
}

void DashboardWindow::Shutdown() noexcept {
    visible_       = false;
    trackingMouse_ = false;
    if (editHwnd_ != nullptr && IsWindow(editHwnd_) && origEditProc_ != nullptr) {
        SetWindowLongPtrW(editHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origEditProc_));
        origEditProc_ = nullptr;
    }
    editHwnd_ = nullptr;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    DestroyInputBrush();
    DestroyFonts();
}

bool DashboardWindow::Show(const DashboardViewModel& viewModel,
                           const DashboardBounds&    savedBounds) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return false;
    }

    viewModel_                = viewModel;
    viewModel_.hovered        = {};
    viewModel_.todoScroll     = 0;
    viewModel_.settingsScroll = 0;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);
    ApplyDwmAppearance(viewModel_.systemTheme);

    RECT  workArea{0, 0, 1920, 1040};
    POINT refPt{(savedBounds.x != constants::kUnsetWindowCoord) ? savedBounds.x : 0,
                (savedBounds.y != constants::kUnsetWindowCoord) ? savedBounds.y : 0};
    HMONITOR mon = (savedBounds.x != constants::kUnsetWindowCoord &&
                    savedBounds.y != constants::kUnsetWindowCoord)
                       ? MonitorFromPoint(refPt, MONITOR_DEFAULTTONEAREST)
                       : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (mon != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(mon, &mi)) {
            workArea = mi.rcWork;
        }
    }

    const RECT rc = ComputeWindowRect(savedBounds, workArea, dpi);
    SetWindowPos(hwnd_,
                 HWND_NOTOPMOST,
                 rc.left,
                 rc.top,
                 rc.right - rc.left,
                 rc.bottom - rc.top,
                 SWP_SHOWWINDOW);
    if (IsIconic(hwnd_) != FALSE) {
        ShowWindow(hwnd_, SW_RESTORE);
    }

    visible_ = true;
    RecalculateLayout();
    SyncEditControlVisibility();
    SetForegroundWindow(hwnd_);
    if (viewModel_.config.dashboardTab == model::DashboardTab::Tasks && editHwnd_ != nullptr) {
        SetFocus(editHwnd_);
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void DashboardWindow::Hide() noexcept {
    if (visible_) {
        NotifyWindowBounds();
    }
    visible_       = false;
    trackingMouse_ = false;
    viewModel_.hovered = {};
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        ShowWindow(editHwnd_, SW_HIDE);
        editVisible_ = false;
    }
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void DashboardWindow::UpdateState(const DashboardViewModel& viewModel) {
    const auto prevHover          = viewModel_.hovered;
    const auto prevTheme          = viewModel_.systemTheme;
    const int  prevDpi            = viewModel_.dpiScale;
    const auto prevTab            = viewModel_.config.dashboardTab;
    const int  prevTodoScroll     = viewModel_.todoScroll;
    const int  prevSettingsScroll = viewModel_.settingsScroll;

    viewModel_                = viewModel;
    viewModel_.hovered        = prevHover;
    viewModel_.todoScroll     = (viewModel_.config.dashboardTab == prevTab) ? prevTodoScroll : 0;
    viewModel_.settingsScroll = (viewModel_.config.dashboardTab == prevTab) ? prevSettingsScroll : 0;

    if (!visible_ || hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }

    if (viewModel_.systemTheme != prevTheme) {
        ApplyDwmAppearance(viewModel_.systemTheme);
    }
    if (viewModel_.dpiScale > 0 && viewModel_.dpiScale != prevDpi) {
        EnsureFonts(viewModel_.dpiScale);
    }

    RecalculateLayout();
    SyncEditControlVisibility();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool DashboardWindow::IsVisible() const noexcept {
    return visible_ && hwnd_ != nullptr && IsWindowVisible(hwnd_) != 0;
}

HWND DashboardWindow::GetHwnd() const noexcept {
    return hwnd_;
}

RECT DashboardWindow::ComputeWindowRect(const DashboardBounds& desired,
                                        const RECT&            workArea,
                                        int                    dpi) noexcept {
    const int minW  = ScaleByDpi(constants::kMinDashboardWidth, dpi);
    const int minH  = ScaleByDpi(constants::kMinDashboardHeight, dpi);
    const int workW = std::max<int>(workArea.right - workArea.left, minW);
    const int workH = std::max<int>(workArea.bottom - workArea.top, minH);

    const bool unset = (desired.x == constants::kUnsetWindowCoord ||
                        desired.y == constants::kUnsetWindowCoord);

    int w = unset ? ScaleByDpi(desired.width, dpi) : desired.width;
    int h = unset ? ScaleByDpi(desired.height, dpi) : desired.height;
    w     = std::clamp<int>(w, minW, workW);
    h     = std::clamp<int>(h, minH, workH);

    int x = unset ? (workArea.left + (workW - w) / 2) : desired.x;
    int y = unset ? (workArea.top + (workH - h) / 2) : desired.y;

    const int maxX = std::max<int>(workArea.left, workArea.right - w);
    const int maxY = std::max<int>(workArea.top, workArea.bottom - h);
    x              = std::clamp<int>(x, workArea.left, maxX);
    y              = std::clamp<int>(y, workArea.top, maxY);

    return RECT{x, y, x + w, y + h};
}

DashboardPalette DashboardWindow::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        DashboardPalette p{};
        p.background        = RGB(246, 247, 249);
        p.sidebarBackground = RGB(238, 240, 244);
        p.cardBackground    = RGB(255, 255, 255);
        p.cardBorder        = RGB(220, 224, 230);
        p.textPrimary       = RGB(24, 24, 26);
        p.textSecondary     = RGB(96, 98, 104);
        p.accent            = RGB(0, 103, 192);
        p.buttonBg          = RGB(236, 239, 243);
        p.buttonHover       = RGB(222, 227, 234);
        p.buttonActive      = RGB(0, 103, 192);
        p.buttonActiveTx    = RGB(255, 255, 255);
        p.acceptBg          = RGB(16, 124, 65);
        p.acceptHover       = RGB(24, 152, 82);
        p.dangerHover       = RGB(196, 43, 28);
        p.inputBg           = RGB(255, 255, 255);
        return p;
    }

    DashboardPalette p{};
    p.background        = RGB(32, 32, 34);
    p.sidebarBackground = RGB(24, 24, 26);
    p.cardBackground    = RGB(43, 43, 46);
    p.cardBorder        = RGB(60, 60, 66);
    p.textPrimary       = RGB(246, 246, 248);
    p.textSecondary     = RGB(168, 170, 176);
    p.accent            = RGB(96, 205, 255);
    p.buttonBg          = RGB(52, 52, 56);
    p.buttonHover       = RGB(68, 68, 74);
    p.buttonActive      = RGB(0, 103, 192);
    p.buttonActiveTx    = RGB(255, 255, 255);
    p.acceptBg          = RGB(16, 124, 65);
    p.acceptHover       = RGB(24, 152, 82);
    p.dangerHover       = RGB(180, 48, 48);
    p.inputBg           = RGB(38, 38, 42);
    return p;
}

DashboardLayout DashboardWindow::ComputeLayout(int                 width,
                                               int                 height,
                                               int                 dpi,
                                               model::DashboardTab activeTab,
                                               int                 settingsScroll) noexcept {
    DashboardLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int pad      = ScaleByDpi(12, dpi);
    const int sGap     = ScaleByDpi(6, dpi);
    const int cPad     = ScaleByDpi(14, dpi);
    const int cGap     = ScaleByDpi(10, dpi);
    const int maxSideW = std::max(ScaleByDpi(120, dpi), width / 3);
    const int sidebarW = std::min(ScaleByDpi(kBaseSidebarWidth, dpi), maxSideW);

    layout.sidebarRect = {0, 0, sidebarW, height};
    layout.contentRect = {sidebarW + 1, 0, width, height};

    const int sLeft  = pad;
    const int sRight = std::max(sLeft + 40, sidebarW - pad);

    // Bottom-pinned sidebar utility controls: [Settings] + [Exit]
    const int footBtnH    = ScaleByDpi(28, dpi);
    const int exitTop     = std::max(pad, height - pad - footBtnH);
    layout.exitBtn        = {sLeft, exitTop, sRight, exitTop + footBtnH};
    const int settingsTop = std::max(pad, exitTop - sGap - footBtnH);
    layout.tabSettingsBtn = {sLeft, settingsTop, sRight, settingsTop + footBtnH};

    // Top sidebar branding & Tasks tab + Clear Done button
    int sy = pad;
    const int brandH        = ScaleByDpi(24, dpi);
    layout.sidebarTitleRect = {sLeft, sy, sRight, sy + brandH};
    sy += brandH + ScaleByDpi(10, dpi);

    const int navBtnH  = ScaleByDpi(30, dpi);
    layout.tabTasksBtn = {sLeft, sy, sRight, sy + navBtnH};
    sy += navBtnH + ScaleByDpi(12, dpi);

    if (activeTab == model::DashboardTab::Tasks && sy + footBtnH <= settingsTop - sGap) {
        layout.todoClearBtn = {sLeft, sy, sRight, sy + footBtnH};
    }

    // Right main content pane
    const int cLeft  = layout.contentRect.left + cPad;
    const int cRight = std::max(cLeft + 60, width - cPad);
    int       cy     = cPad;

    const int hdrH    = ScaleByDpi(24, dpi);
    layout.headerRect = {cLeft, cy, cRight, cy + hdrH};
    cy += hdrH + cGap;

    const int contentBottom = std::max(cy + ScaleByDpi(60, dpi), height - cPad);

    // Tasks tab layout: direct top input + full-height checklist
    {
        int       ty        = cy;
        const int inputH    = ScaleByDpi(32, dpi);
        const int acceptW   = ScaleByDpi(38, dpi);
        layout.todoInputBox = {cLeft, ty, cRight - acceptW - ScaleByDpi(6, dpi), ty + inputH};
        const int editPadX  = ScaleByDpi(8, dpi);
        const int editPadY  = ScaleByDpi(6, dpi);
        layout.todoEditRect = {layout.todoInputBox.left + editPadX,
                               layout.todoInputBox.top + editPadY,
                               layout.todoInputBox.right - editPadX,
                               layout.todoInputBox.bottom - editPadY};
        layout.todoAcceptBtn = {cRight - acceptW, ty, cRight, ty + inputH};
        ty += inputH + cGap;

        layout.todoListRect = {cLeft, ty, cRight, std::max(ty + ScaleByDpi(40, dpi), contentBottom)};
    }

    // Scrollable Settings tab layout: all 7 Desktop Tasks Widget customization cards
    if (activeTab == model::DashboardTab::Settings) {
        const int scrollBarSpace = ScaleByDpi(10, dpi);
        layout.settingsViewport  = {cLeft, cy, cRight, contentBottom};

        const int cardLeft  = cLeft;
        const int cardRight = std::max(cLeft + 80, cRight - scrollBarSpace);
        const int cardPad   = ScaleByDpi(10, dpi);
        const int lblH      = ScaleByDpi(16, dpi);
        const int btnH      = ScaleByDpi(28, dpi);
        const int btnGap    = ScaleByDpi(6, dpi);
        const int cardH     = cardPad + lblH + ScaleByDpi(6, dpi) + btnH + cardPad;
        const int cardGap   = ScaleByDpi(8, dpi);
        const int inL       = cardLeft + cardPad;
        const int inR       = cardRight - cardPad;
        const int inW       = std::max(80, inR - inL);

        const int totalH = 7 * cardH + 6 * cardGap;
        layout.settingsTotalHeight = totalH;

        const int viewH     = std::max<int>(1, layout.settingsViewport.bottom - layout.settingsViewport.top);
        const int maxScroll = std::max(0, totalH - viewH);
        const int clamped   = std::clamp(settingsScroll, 0, maxScroll);

        int sty = cy - clamped;

        const int halfW    = (inW - btnGap) / 2;
        const int thirdW   = (inW - 2 * btnGap) / 3;
        const int quarterW = (inW - 3 * btnGap) / 4;

        // 1. Desktop Tasks Widget (On | Off)
        layout.cardEnabled   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblEnabled    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        int by               = layout.lblEnabled.bottom + btnGap;
        layout.btnEnabledOn  = {inL, by, inL + halfW, by + btnH};
        layout.btnEnabledOff = {inL + halfW + btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 2. Windows 11 Theme (Auto | Dark | Light)
        layout.cardTheme     = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblTheme      = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                   = layout.lblTheme.bottom + btnGap;
        layout.btnThemeAuto  = {inL, by, inL + thirdW, by + btnH};
        layout.btnThemeDark  = {inL + thirdW + btnGap, by, inL + 2 * thirdW + btnGap, by + btnH};
        layout.btnThemeLight = {inL + 2 * thirdW + 2 * btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 3. Position & Drag Lock (Locked | Unlocked | Reset Pos)
        layout.cardPosition   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblPosition    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                    = layout.lblPosition.bottom + btnGap;
        layout.btnPosLocked   = {inL, by, inL + thirdW, by + btnH};
        layout.btnPosUnlocked = {inL + thirdW + btnGap, by, inL + 2 * thirdW + btnGap, by + btnH};
        layout.btnPosReset    = {inL + 2 * thirdW + 2 * btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 4. Window Layer (Desktop Homescreen | Always on Top)
        layout.cardLayer       = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblLayer        = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                     = layout.lblLayer.bottom + btnGap;
        layout.btnLayerDesktop = {inL, by, inL + halfW, by + btnH};
        layout.btnLayerTopmost = {inL + halfW + btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 5. Opacity (75% | 85% | 95% | 100%)
        layout.cardOpacity   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblOpacity    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                   = layout.lblOpacity.bottom + btnGap;
        layout.btnOpacity75  = {inL, by, inL + quarterW, by + btnH};
        layout.btnOpacity85  = {inL + quarterW + btnGap, by, inL + 2 * quarterW + btnGap, by + btnH};
        layout.btnOpacity95  = {inL + 2 * quarterW + 2 * btnGap, by, inL + 3 * quarterW + 2 * btnGap, by + btnH};
        layout.btnOpacity100 = {inL + 3 * quarterW + 3 * btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 6. Widget Size (Compact | Medium | Large)
        layout.cardSize       = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblSize        = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                    = layout.lblSize.bottom + btnGap;
        layout.btnSizeCompact = {inL, by, inL + thirdW, by + btnH};
        layout.btnSizeMedium  = {inL + thirdW + btnGap, by, inL + 2 * thirdW + btnGap, by + btnH};
        layout.btnSizeLarge   = {inL + 2 * thirdW + 2 * btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 7. Task Filter (Pending Only | Show Completed)
        layout.cardFilter       = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblFilter        = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                      = layout.lblFilter.bottom + btnGap;
        layout.btnFilterPending = {inL, by, inL + halfW, by + btnH};
        layout.btnFilterAll     = {inL + halfW + btnGap, by, inR, by + btnH};
    }

    return layout;
}

std::vector<DashboardTodoRowRects> DashboardWindow::ComputeTodoRows(
    const RECT&                        listRect,
    const std::vector<todo::TodoItem>& items,
    int                                scrollOffset,
    int                                dpi) {
    std::vector<DashboardTodoRowRects> rows;
    const int                          listH = listRect.bottom - listRect.top;
    if (items.empty() || listH <= 0) {
        return rows;
    }

    const int padX      = ScaleByDpi(8, dpi);
    const int padY      = ScaleByDpi(4, dpi);
    const int rowH      = ScaleByDpi(kBaseTodoRowH, dpi);
    const int checkSize = ScaleByDpi(16, dpi);
    const int delSize   = ScaleByDpi(20, dpi);
    const int scrollW   = ScaleByDpi(6, dpi);

    const int maxScroll =
        std::max(0, static_cast<int>(items.size()) * rowH - std::max(1, listH - 2 * padY));
    const int clampedScroll = std::clamp(scrollOffset, 0, maxScroll);

    int y = listRect.top + padY - clampedScroll;
    for (const auto& item : items) {
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH;

        if (rowBottom <= listRect.top + 2 || rowTop >= listRect.bottom - 2) {
            continue;
        }

        DashboardTodoRowRects r{};
        r.itemId    = item.id;
        r.rowRect   = {listRect.left + 2,
                       std::max<int>(rowTop, listRect.top + 2),
                       listRect.right - scrollW,
                       std::min<int>(rowBottom, listRect.bottom - 2)};
        const int cy = (rowTop + rowBottom) / 2;
        r.checkRect = {listRect.left + padX,
                       cy - checkSize / 2,
                       listRect.left + padX + checkSize,
                       cy - checkSize / 2 + checkSize};
        r.deleteBtn = {r.rowRect.right - delSize - ScaleByDpi(4, dpi),
                       cy - delSize / 2,
                       r.rowRect.right - ScaleByDpi(4, dpi),
                       cy - delSize / 2 + delSize};
        r.textRect  = {r.checkRect.right + ScaleByDpi(8, dpi),
                       rowTop,
                       r.deleteBtn.left - ScaleByDpi(4, dpi),
                       rowBottom};
        rows.push_back(r);
    }
    return rows;
}

DashboardHitResult DashboardWindow::HitTest(int                                       x,
                                            int                                       y,
                                            model::DashboardTab                       activeTab,
                                            const DashboardLayout&                    layout,
                                            const std::vector<DashboardTodoRowRects>& todoRows) noexcept {
    if (PointInRect(x, y, layout.tabTasksBtn)) return {DashboardAction::SelectTabTasks, 0};
    if (PointInRect(x, y, layout.tabSettingsBtn)) return {DashboardAction::SelectTabSettings, 0};
    if (PointInRect(x, y, layout.exitBtn)) return {DashboardAction::Exit, 0};

    if (activeTab == model::DashboardTab::Tasks) {
        if (PointInRect(x, y, layout.todoClearBtn)) return {DashboardAction::TodoClearCompleted, 0};
        if (PointInRect(x, y, layout.todoAcceptBtn)) return {DashboardAction::TodoAcceptInput, 0};
        if (PointInRect(x, y, layout.todoListRect)) {
            for (const auto& row : todoRows) {
                if (PointInRect(x, y, row.deleteBtn)) {
                    return {DashboardAction::TodoDeleteItem, row.itemId};
                }
                if (PointInRect(x, y, row.rowRect)) {
                    return {DashboardAction::TodoToggleItem, row.itemId};
                }
            }
        }
        return {};
    }

    // Settings tab buttons (clipped strictly to settingsViewport)
    if (!PointInRect(x, y, layout.settingsViewport)) {
        return {};
    }
    if (PointInRect(x, y, layout.btnEnabledOn)) return {DashboardAction::WidgetEnableOn, 0};
    if (PointInRect(x, y, layout.btnEnabledOff)) return {DashboardAction::WidgetEnableOff, 0};
    if (PointInRect(x, y, layout.btnThemeAuto)) return {DashboardAction::WidgetThemeAuto, 0};
    if (PointInRect(x, y, layout.btnThemeDark)) return {DashboardAction::WidgetThemeDark, 0};
    if (PointInRect(x, y, layout.btnThemeLight)) return {DashboardAction::WidgetThemeLight, 0};
    if (PointInRect(x, y, layout.btnPosLocked)) return {DashboardAction::WidgetLockStatic, 0};
    if (PointInRect(x, y, layout.btnPosUnlocked)) return {DashboardAction::WidgetUnlockDrag, 0};
    if (PointInRect(x, y, layout.btnPosReset)) return {DashboardAction::WidgetResetPosition, 0};
    if (PointInRect(x, y, layout.btnLayerDesktop)) return {DashboardAction::WidgetLayerDesktop, 0};
    if (PointInRect(x, y, layout.btnLayerTopmost)) return {DashboardAction::WidgetLayerTopmost, 0};
    if (PointInRect(x, y, layout.btnOpacity75)) return {DashboardAction::WidgetOpacity75, 0};
    if (PointInRect(x, y, layout.btnOpacity85)) return {DashboardAction::WidgetOpacity85, 0};
    if (PointInRect(x, y, layout.btnOpacity95)) return {DashboardAction::WidgetOpacity95, 0};
    if (PointInRect(x, y, layout.btnOpacity100)) return {DashboardAction::WidgetOpacity100, 0};
    if (PointInRect(x, y, layout.btnSizeCompact)) return {DashboardAction::WidgetSizeCompact, 0};
    if (PointInRect(x, y, layout.btnSizeMedium)) return {DashboardAction::WidgetSizeMedium, 0};
    if (PointInRect(x, y, layout.btnSizeLarge)) return {DashboardAction::WidgetSizeLarge, 0};
    if (PointInRect(x, y, layout.btnFilterPending)) return {DashboardAction::WidgetFilterPending, 0};
    if (PointInRect(x, y, layout.btnFilterAll)) return {DashboardAction::WidgetFilterAll, 0};

    return {};
}

bool DashboardWindow::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }
    DestroyFonts();

    titleFont_  = CreateUiFont(11, effectiveDpi, FW_SEMIBOLD);
    labelFont_  = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    smallFont_  = CreateUiFont(9, effectiveDpi, FW_NORMAL);
    strikeFont_ = CreateUiFont(9, effectiveDpi, FW_NORMAL, TRUE);
    fontDpi_    = effectiveDpi;
    return titleFont_ != nullptr && labelFont_ != nullptr;
}

void DashboardWindow::DestroyFonts() noexcept {
    auto del = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(titleFont_);
    del(labelFont_);
    del(smallFont_);
    del(strikeFont_);
    fontDpi_      = 0;
    lastEditFont_ = nullptr;
}

void DashboardWindow::EnsureInputBrush(COLORREF bgColor) {
    if (inputBrush_ != nullptr && inputBrushColor_ == bgColor) {
        return;
    }
    DestroyInputBrush();
    inputBrush_      = CreateSolidBrush(bgColor);
    inputBrushColor_ = bgColor;
}

void DashboardWindow::DestroyInputBrush() noexcept {
    if (inputBrush_ != nullptr) {
        DeleteObject(inputBrush_);
        inputBrush_      = nullptr;
        inputBrushColor_ = CLR_INVALID;
    }
}

void DashboardWindow::ApplyDwmAppearance(model::SystemTheme theme) const {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    const BOOL dark = (theme == model::SystemTheme::Dark) ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
}

void DashboardWindow::RecalculateLayout() {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    RECT rc{};
    if (!GetClientRect(hwnd_, &rc)) {
        return;
    }
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    layout_       = ComputeLayout(rc.right - rc.left,
                                  rc.bottom - rc.top,
                                  dpi,
                                  viewModel_.config.dashboardTab,
                                  viewModel_.settingsScroll);
    if (viewModel_.todos != nullptr) {
        todoRows_ = ComputeTodoRows(layout_.todoListRect, *viewModel_.todos, viewModel_.todoScroll, dpi);
    } else {
        todoRows_.clear();
    }
}

void DashboardWindow::SyncEditControlVisibility() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }

    const bool shouldShow = (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Tasks);
    if (!shouldShow) {
        if (editVisible_) {
            ShowWindow(editHwnd_, SW_HIDE);
            editVisible_ = false;
        }
        return;
    }

    if (smallFont_ != nullptr && lastEditFont_ != smallFont_) {
        SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
        lastEditFont_ = smallFont_;
    }
    if (!RectsEqual(lastEditRect_, layout_.todoEditRect)) {
        SetWindowPos(editHwnd_,
                     nullptr,
                     layout_.todoEditRect.left,
                     layout_.todoEditRect.top,
                     std::max<int>(20, layout_.todoEditRect.right - layout_.todoEditRect.left),
                     std::max<int>(18, layout_.todoEditRect.bottom - layout_.todoEditRect.top),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        lastEditRect_ = layout_.todoEditRect;
    }
    if (!editVisible_) {
        ShowWindow(editHwnd_, SW_SHOW);
        editVisible_ = true;
    }
}

void DashboardWindow::CommitTodoInput() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }
    const int len = GetWindowTextLengthW(editHwnd_);
    if (len <= 0) {
        return;
    }
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    GetWindowTextW(editHwnd_, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));

    SetWindowTextW(editHwnd_, L"");
    if (onTodoAdd_) {
        onTodoAdd_(buf);
    }
    SetFocus(editHwnd_);
}

bool DashboardWindow::PaintToDc(HDC                       targetDc,
                                int                       width,
                                int                       height,
                                const DashboardViewModel& viewModel) {
    if (targetDc == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const DashboardPalette pal    = GetPaletteForTheme(viewModel.systemTheme);
    const DashboardLayout  layout = ComputeLayout(
        width, height, dpi, viewModel.config.dashboardTab, viewModel.settingsScroll);

    HDC     memDc  = CreateCompatibleDC(targetDc);
    HBITMAP memBmp = CreateCompatibleBitmap(targetDc, width, height);
    if (memDc == nullptr || memBmp == nullptr) {
        if (memBmp != nullptr) DeleteObject(memBmp);
        if (memDc != nullptr) DeleteDC(memDc);
        return false;
    }
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    // Fill main content & sidebar backgrounds
    HBRUSH mainBg = CreateSolidBrush(pal.background);
    RECT   fullRc{0, 0, width, height};
    FillRect(memDc, &fullRc, mainBg);
    DeleteObject(mainBg);

    HBRUSH sideBg = CreateSolidBrush(pal.sidebarBackground);
    FillRect(memDc, &layout.sidebarRect, sideBg);
    DeleteObject(sideBg);

    // Vertical sidebar divider
    HPEN    divPen = CreatePen(PS_SOLID, 1, pal.cardBorder);
    HGDIOBJ oldPen = SelectObject(memDc, divPen);
    MoveToEx(memDc, layout.sidebarRect.right, 0, nullptr);
    LineTo(memDc, layout.sidebarRect.right, height);
    SelectObject(memDc, oldPen);
    DeleteObject(divPen);

    SetBkMode(memDc, TRANSPARENT);
    const int btnRadius  = ScaleByDpi(6, dpi);
    const int cardRadius = ScaleByDpi(8, dpi);

    auto drawBtn = [&](const RECT&     r,
                       const wchar_t*  text,
                       bool            active,
                       DashboardAction act,
                       bool            danger = false,
                       bool            accept = false) {
        if (r.right <= r.left || r.bottom <= r.top) {
            return;
        }
        const bool hovered = (viewModel.hovered.action == act);
        COLORREF   fill    = pal.buttonBg;
        COLORREF   fg      = pal.textPrimary;
        if (accept) {
            fill = hovered ? pal.acceptHover : pal.acceptBg;
            fg   = RGB(255, 255, 255);
        } else if (danger && hovered) {
            fill = pal.dangerHover;
            fg   = RGB(255, 255, 255);
        } else if (active) {
            fill = pal.buttonActive;
            fg   = pal.buttonActiveTx;
        } else if (hovered) {
            fill = pal.buttonHover;
        }

        DrawRoundedPanel(memDc, r, btnRadius, fill, active ? pal.buttonActive : pal.cardBorder);
        SelectObject(memDc, labelFont_);
        SetTextColor(memDc, fg);
        RECT tr = r;
        DrawTextW(memDc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };

    // Sidebar title
    HGDIOBJ oldFont = SelectObject(memDc, titleFont_);
    SetTextColor(memDc, pal.textPrimary);
    RECT sTitleRc = layout.sidebarTitleRect;
    DrawTextW(memDc, L"TaskNotes", -1, &sTitleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Pending count on Tasks sidebar tab
    size_t pendingCount = 0;
    if (viewModel.todos != nullptr) {
        for (const auto& t : *viewModel.todos) {
            if (!t.completed) {
                ++pendingCount;
            }
        }
    }
    const std::wstring tasksTabLabel = L"Tasks (" + std::to_wstring(pendingCount) + L")";

    drawBtn(layout.tabTasksBtn,
            tasksTabLabel.c_str(),
            viewModel.config.dashboardTab == model::DashboardTab::Tasks,
            DashboardAction::SelectTabTasks);

    if (viewModel.config.dashboardTab == model::DashboardTab::Tasks) {
        drawBtn(layout.todoClearBtn, L"Clear Done", false, DashboardAction::TodoClearCompleted);
    }

    drawBtn(layout.tabSettingsBtn,
            L"Settings",
            viewModel.config.dashboardTab == model::DashboardTab::Settings,
            DashboardAction::SelectTabSettings);
    drawBtn(layout.exitBtn, L"Exit", false, DashboardAction::Exit, true);

    // Content header
    SelectObject(memDc, titleFont_);
    SetTextColor(memDc, pal.textPrimary);
    RECT hdrRc = layout.headerRect;
    DrawTextW(memDc,
              (viewModel.config.dashboardTab == model::DashboardTab::Tasks)
                  ? L"Tasks & Notes"
                  : L"Desktop Widget Settings",
              -1,
              &hdrRc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    if (viewModel.config.dashboardTab == model::DashboardTab::Tasks) {
        // Direct input frame + green accept button
        DrawRoundedPanel(memDc, layout.todoInputBox, btnRadius, pal.inputBg, pal.accent);
        drawBtn(layout.todoAcceptBtn,
                L"\x2713",
                false,
                DashboardAction::TodoAcceptInput,
                false,
                true);

        // Checklist container
        DrawRoundedPanel(memDc, layout.todoListRect, cardRadius, pal.cardBackground, pal.cardBorder);

        if (viewModel.todos == nullptr || viewModel.todos->empty()) {
            SelectObject(memDc, smallFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT emptyRc = layout.todoListRect;
            emptyRc.top += ScaleByDpi(24, dpi);
            DrawTextW(memDc,
                      L"No tasks yet. Type a note above and press Enter.",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_SINGLELINE);
        } else {
            const auto rows = ComputeTodoRows(
                layout.todoListRect, *viewModel.todos, viewModel.todoScroll, dpi);
            const int checkRadius = ScaleByDpi(4, dpi);

            for (const auto& row : rows) {
                const todo::TodoItem* itemPtr = nullptr;
                for (const auto& item : *viewModel.todos) {
                    if (item.id == row.itemId) {
                        itemPtr = &item;
                        break;
                    }
                }
                if (itemPtr == nullptr) {
                    continue;
                }

                const bool rowHovered =
                    ((viewModel.hovered.action == DashboardAction::TodoToggleItem ||
                      viewModel.hovered.action == DashboardAction::TodoDeleteItem) &&
                     viewModel.hovered.itemId == row.itemId);
                if (rowHovered) {
                    DrawRoundedPanel(memDc, row.rowRect, btnRadius, pal.buttonHover, pal.buttonHover);
                }

                if (itemPtr->completed) {
                    DrawRoundedPanel(memDc, row.checkRect, checkRadius, pal.accent, pal.accent);
                    SelectObject(memDc, labelFont_);
                    SetTextColor(memDc, RGB(20, 20, 20));
                    RECT chkRc = row.checkRect;
                    DrawTextW(memDc, L"\x2713", -1, &chkRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else {
                    DrawRoundedPanel(
                        memDc, row.checkRect, checkRadius, pal.background, pal.textSecondary);
                }

                SelectObject(memDc, itemPtr->completed ? strikeFont_ : smallFont_);
                SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.textPrimary);
                RECT txtRc = row.textRect;
                DrawTextW(memDc,
                          itemPtr->text.c_str(),
                          -1,
                          &txtRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                if (rowHovered) {
                    const bool delHover =
                        (viewModel.hovered.action == DashboardAction::TodoDeleteItem &&
                         viewModel.hovered.itemId == row.itemId);
                    DrawRoundedPanel(memDc,
                                     row.deleteBtn,
                                     ScaleByDpi(4, dpi),
                                     delHover ? pal.dangerHover : pal.buttonBg,
                                     delHover ? pal.dangerHover : pal.cardBorder);
                    SelectObject(memDc, labelFont_);
                    SetTextColor(memDc, delHover ? RGB(255, 255, 255) : pal.textSecondary);
                    RECT delRc = row.deleteBtn;
                    DrawTextW(memDc, L"\x00D7", -1, &delRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
            }
        }
    } else {
        // Scrollable Settings viewport
        const int savedDc = SaveDC(memDc);
        IntersectClipRect(memDc,
                          layout.settingsViewport.left,
                          layout.settingsViewport.top,
                          layout.settingsViewport.right,
                          layout.settingsViewport.bottom);

        auto drawCardLabel = [&](const RECT& cardRc, const RECT& lblRc, const wchar_t* title) {
            DrawRoundedPanel(memDc, cardRc, cardRadius, pal.cardBackground, pal.cardBorder);
            SelectObject(memDc, labelFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT lr = lblRc;
            DrawTextW(memDc, title, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        };

        const auto& cfg = viewModel.config;

        drawCardLabel(layout.cardEnabled, layout.lblEnabled, L"Homescreen Tasks Widget");
        drawBtn(layout.btnEnabledOn, L"On (Permanent)", cfg.widgetEnabled, DashboardAction::WidgetEnableOn);
        drawBtn(layout.btnEnabledOff, L"Off", !cfg.widgetEnabled, DashboardAction::WidgetEnableOff);

        drawCardLabel(layout.cardTheme, layout.lblTheme, L"Windows 11 Theme");
        drawBtn(layout.btnThemeAuto, L"Auto (Win 11)", cfg.widgetTheme == model::WidgetThemeMode::Auto, DashboardAction::WidgetThemeAuto);
        drawBtn(layout.btnThemeDark, L"Dark", cfg.widgetTheme == model::WidgetThemeMode::Dark, DashboardAction::WidgetThemeDark);
        drawBtn(layout.btnThemeLight, L"Light", cfg.widgetTheme == model::WidgetThemeMode::Light, DashboardAction::WidgetThemeLight);

        drawCardLabel(layout.cardPosition, layout.lblPosition, L"Position & Drag Lock");
        drawBtn(layout.btnPosLocked, L"Locked (Static)", cfg.widgetLocked, DashboardAction::WidgetLockStatic);
        drawBtn(layout.btnPosUnlocked, L"Unlocked (Drag)", !cfg.widgetLocked, DashboardAction::WidgetUnlockDrag);
        drawBtn(layout.btnPosReset, L"Reset Pos", false, DashboardAction::WidgetResetPosition);

        drawCardLabel(layout.cardLayer, layout.lblLayer, L"Window Layer Behavior");
        drawBtn(layout.btnLayerDesktop, L"Desktop (Homescreen)", !cfg.widgetTopmost, DashboardAction::WidgetLayerDesktop);
        drawBtn(layout.btnLayerTopmost, L"Always on Top", cfg.widgetTopmost, DashboardAction::WidgetLayerTopmost);

        drawCardLabel(layout.cardOpacity, layout.lblOpacity, L"Widget Opacity");
        drawBtn(layout.btnOpacity75, L"75%", cfg.widgetOpacityPct == 75, DashboardAction::WidgetOpacity75);
        drawBtn(layout.btnOpacity85, L"85%", cfg.widgetOpacityPct == 85, DashboardAction::WidgetOpacity85);
        drawBtn(layout.btnOpacity95, L"95%", cfg.widgetOpacityPct == 95, DashboardAction::WidgetOpacity95);
        drawBtn(layout.btnOpacity100, L"100%", cfg.widgetOpacityPct == 100, DashboardAction::WidgetOpacity100);

        drawCardLabel(layout.cardSize, layout.lblSize, L"Widget Size");
        drawBtn(layout.btnSizeCompact, L"Compact", cfg.widgetSize == model::WidgetSizePreset::Compact, DashboardAction::WidgetSizeCompact);
        drawBtn(layout.btnSizeMedium, L"Medium", cfg.widgetSize == model::WidgetSizePreset::Medium, DashboardAction::WidgetSizeMedium);
        drawBtn(layout.btnSizeLarge, L"Large", cfg.widgetSize == model::WidgetSizePreset::Large, DashboardAction::WidgetSizeLarge);

        drawCardLabel(layout.cardFilter, layout.lblFilter, L"Displayed Tasks");
        drawBtn(layout.btnFilterPending, L"Pending Only", !cfg.widgetShowCompleted, DashboardAction::WidgetFilterPending);
        drawBtn(layout.btnFilterAll, L"Show Completed", cfg.widgetShowCompleted, DashboardAction::WidgetFilterAll);

        RestoreDC(memDc, savedDc);

        // Slim scrollbar indicator on the right edge of Settings viewport
        const int viewH = layout.settingsViewport.bottom - layout.settingsViewport.top;
        if (layout.settingsTotalHeight > viewH && viewH > 20) {
            const int barW      = ScaleByDpi(4, dpi);
            const int barX      = layout.settingsViewport.right - barW;
            const int maxScroll = layout.settingsTotalHeight - viewH;
            const int clamped   = std::clamp(viewModel.settingsScroll, 0, maxScroll);
            const int thumbH    = std::max(ScaleByDpi(28, dpi), (viewH * viewH) / layout.settingsTotalHeight);
            const int thumbY    = layout.settingsViewport.top +
                                  ((viewH - thumbH) * clamped) / std::max(1, maxScroll);
            RECT   thumbRc{barX, thumbY, barX + barW, thumbY + thumbH};
            HBRUSH thumbBr = CreateSolidBrush(pal.textSecondary);
            FillRect(memDc, &thumbRc, thumbBr);
            DeleteObject(thumbBr);
        }
    }

    SelectObject(memDc, oldFont);
    BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    return true;
}

void DashboardWindow::NotifyWindowBounds() {
    if (hwnd_ == nullptr || !IsWindow(hwnd_) || !onBoundsChanged_) {
        return;
    }
    if (IsIconic(hwnd_) != FALSE || IsZoomed(hwnd_) != FALSE) {
        return;
    }
    RECT rc{};
    if (GetWindowRect(hwnd_, &rc)) {
        onBoundsChanged_(rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top);
    }
}

void DashboardWindow::UpdateHover(int x, int y) {
    const DashboardHitResult next =
        HitTest(x, y, viewModel_.config.dashboardTab, layout_, todoRows_);
    if (next.action != viewModel_.hovered.action || next.itemId != viewModel_.hovered.itemId) {
        viewModel_.hovered = next;
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DashboardWindow::ScrollCurrentView(int deltaNotches) {
    const int dpi  = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int step = ScaleByDpi(36, dpi);

    if (viewModel_.config.dashboardTab == model::DashboardTab::Tasks) {
        if (viewModel_.todos == nullptr) {
            return;
        }
        const int rowH      = ScaleByDpi(kBaseTodoRowH, dpi);
        const int listH     = std::max<int>(1, layout_.todoListRect.bottom - layout_.todoListRect.top);
        const int maxScroll = std::max(0, static_cast<int>(viewModel_.todos->size()) * rowH - listH + 8);
        const int next      = std::clamp(viewModel_.todoScroll - deltaNotches * step, 0, maxScroll);
        if (next != viewModel_.todoScroll) {
            viewModel_.todoScroll = next;
            RecalculateLayout();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    } else {
        const int viewH     = std::max<int>(1, layout_.settingsViewport.bottom - layout_.settingsViewport.top);
        const int maxScroll = std::max(0, layout_.settingsTotalHeight - viewH);
        const int next      = std::clamp(viewModel_.settingsScroll - deltaNotches * step, 0, maxScroll);
        if (next != viewModel_.settingsScroll) {
            viewModel_.settingsScroll = next;
            RecalculateLayout();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

LRESULT CALLBACK DashboardWindow::EditSubclassProc(HWND   hwnd,
                                                   UINT   msg,
                                                   WPARAM wParam,
                                                   LPARAM lParam) {
    auto* self = reinterpret_cast<DashboardWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr && msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            PostMessageW(self->hwnd_, kMsgCommitTodo, 0, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            SetWindowTextW(hwnd, L"");
            return 0;
        }
    }
    if (self != nullptr && msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        return 0;
    }
    if (self != nullptr && self->origEditProc_ != nullptr) {
        return CallWindowProcW(self->origEditProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK DashboardWindow::StaticWndProc(HWND   hwnd,
                                                UINT   msg,
                                                WPARAM wParam,
                                                LPARAM lParam) {
    DashboardWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self     = static_cast<DashboardWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DashboardWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DashboardWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETMINMAXINFO: {
            auto*     mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
            if (mmi != nullptr) {
                mmi->ptMinTrackSize.x = ScaleByDpi(constants::kMinDashboardWidth, dpi);
                mmi->ptMinTrackSize.y = ScaleByDpi(constants::kMinDashboardHeight, dpi);
            }
            return 0;
        }

        case WM_SIZE:
            RecalculateLayout();
            SyncEditControlVisibility();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case WM_EXITSIZEMOVE:
            NotifyWindowBounds();
            return 0;

        case WM_CLOSE:
            Hide();
            return 0;

        case WM_CTLCOLOREDIT: {
            auto*                  dc  = reinterpret_cast<HDC>(wParam);
            const DashboardPalette pal = GetPaletteForTheme(viewModel_.systemTheme);
            EnsureInputBrush(pal.inputBg);
            SetTextColor(dc, pal.textPrimary);
            SetBkColor(dc, pal.inputBg);
            return reinterpret_cast<LRESULT>(inputBrush_);
        }

        case kMsgCommitTodo:
            CommitTodoInput();
            return 0;

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC         dc = BeginPaint(hwnd, &ps);
            RECT        rc{};
            GetClientRect(hwnd, &rc);
            PaintToDc(dc, rc.right - rc.left, rc.bottom - rc.top, viewModel_);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize    = sizeof(tme);
                tme.dwFlags   = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            UpdateHover(x, y);
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            UpdateHover(-1, -1);
            return 0;

        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
            if (delta != 0) {
                ScrollCurrentView(delta);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            const int                x = static_cast<short>(LOWORD(lParam));
            const int                y = static_cast<short>(HIWORD(lParam));
            const DashboardHitResult hit =
                HitTest(x, y, viewModel_.config.dashboardTab, layout_, todoRows_);
            if (hit.action == DashboardAction::TodoAcceptInput) {
                CommitTodoInput();
            } else if (hit.action != DashboardAction::None && onAction_) {
                onAction_(hit.action, hit.itemId);
            }
            return 0;
        }

        case WM_DPICHANGED: {
            const int newDpi = HIWORD(wParam);
            if (newDpi > 0) {
                viewModel_.dpiScale = newDpi;
                EnsureFonts(newDpi);
            }
            const auto* suggested = reinterpret_cast<const RECT*>(lParam);
            if (suggested != nullptr) {
                SetWindowPos(hwnd,
                             nullptr,
                             suggested->left,
                             suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            RecalculateLayout();
            SyncEditControlVisibility();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace tasknotes::ui
