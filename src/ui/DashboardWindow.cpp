#include "tasknotes/ui/DashboardWindow.h"

#include "tasknotes/core/Constants.h"
#include "resource.h"

#include <algorithm>
#include <cstdlib>
#include <string>

namespace tasknotes::ui {

namespace {

constexpr int      kBaseSidebarWidth         = 212;
constexpr int      kBaseTodoRowH             = 36;
constexpr int      kMaxTodoChars             = 4096;
constexpr int      kMaxTodoInputLines        = 4;
constexpr UINT     kMsgCommitTodo            = WM_APP + 10;
constexpr UINT_PTR kTimerSmoothScroll        = 202;
constexpr DWORD    kDwmwaUseImmersiveDarkMode = 20;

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

int EstimateTodoRowHeight(const std::wstring& text, int textWidthPx, int dpi) noexcept {
    const int padY      = ScaleByDpi(8, dpi);
    const int lineH     = ScaleByDpi(18, dpi);
    const int minRowH   = ScaleByDpi(kBaseTodoRowH, dpi);
    const int charW     = std::max(5, ScaleByDpi(7, dpi));
    const int charsLine = std::max(12, textWidthPx / charW);

    int    totalLines = 0;
    size_t pos        = 0;
    while (pos <= text.size()) {
        const size_t nl      = text.find(L'\n', pos);
        const size_t end     = (nl == std::wstring::npos) ? text.size() : nl;
        const size_t len     = end - pos;
        const int    wrapped = (len == 0)
                                   ? 1
                                   : static_cast<int>((len + static_cast<size_t>(charsLine) - 1) /
                                                      static_cast<size_t>(charsLine));
        totalLines += wrapped;
        if (totalLines >= 6) {
            totalLines = 6;
            break;
        }
        if (nl == std::wstring::npos) {
            break;
        }
        pos = nl + 1;
    }
    totalLines = std::clamp(totalLines, 1, 6);
    return std::max(minRowH, padY * 2 + totalLines * lineH);
}

} // namespace

DashboardWindow::~DashboardWindow() {
    Shutdown();
}

bool DashboardWindow::Initialize(HINSTANCE                          instance,
                                 ActionCallback                     onAction,
                                 TodoAddCallback                    onTodoAdd,
                                 BoundsChangedCallback              onBoundsChanged,
                                 NotesWorkspaceView::ActionCallback onNotesAction,
                                 NotesWorkspaceView::SaveCallback   onNotesSave,
                                 NotesWorkspaceView::SearchCallback onNotesSearch,
                                 ScratchpadView::ChangeCallback     onScratchpadChanged,
                                 DailyScheduleView::ActionCallback  onDailyAction,
                                 DailyScheduleView::AddTaskCallback onDailyAddTask) {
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
                            L"TaskNotes \x2014 Tasks, Notes & Settings",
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
                                WS_CHILD | ES_LEFT | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
                                0,
                                0,
                                100,
                                22,
                                hwnd_,
                                reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCtrlIdTodoInput)),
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

    notesView_.Initialize(hwnd_,
                          instance,
                          std::move(onNotesAction),
                          std::move(onNotesSave),
                          std::move(onNotesSearch));

    scratchpadView_.Initialize(
        hwnd_,
        instance,
        [this](EditorShortcut sc) {
            if (sc == EditorShortcut::FocusSearch) {
                notesView_.FocusSearch();
            } else if (sc == EditorShortcut::NewPage && onAction_) {
                onAction_(DashboardAction::NotesNewPage, 0);
            }
        },
        std::move(onScratchpadChanged));

    dailyView_.Initialize(hwnd_, instance, std::move(onDailyAction), std::move(onDailyAddTask));
    return true;
}

void DashboardWindow::Shutdown() noexcept {
    StopSmoothScrollTimer();
    EndActiveScrollbarDrag();
    visible_       = false;
    trackingMouse_ = false;
    notesView_.FlushIfDirty();
    notesView_.Shutdown();
    scratchpadView_.Shutdown();
    dailyView_.Shutdown();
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
    todoScrollState_          = {};
    settingsScrollState_      = {};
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
    } else if (viewModel_.config.dashboardTab == model::DashboardTab::Daily) {
        dailyView_.FocusInput();
    } else if (viewModel_.config.dashboardTab == model::DashboardTab::Notes) {
        notesView_.FocusBody();
    } else if (viewModel_.config.dashboardTab == model::DashboardTab::Scratchpad) {
        scratchpadView_.FocusBody();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    return true;
}

void DashboardWindow::Hide() noexcept {
    StopSmoothScrollTimer();
    EndActiveScrollbarDrag();
    notesView_.FlushIfDirty();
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
    notesView_.UpdateView(
        viewModel_.notes, layout_.sidebarNotesBounds, layout_.notesBounds, false, false);
    scratchpadView_.UpdateView(viewModel_.scratchpad, layout_.notesBounds, false);
    dailyView_.UpdateView(viewModel_.daily, layout_.notesBounds, false);
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
}

void DashboardWindow::LoadNotePage(const notes::NotePage& page, bool focusTitle) {
    notesView_.LoadPageContent(page, focusTitle);
}

void DashboardWindow::ClearNotePage() {
    notesView_.ClearEditorContent();
}

bool DashboardWindow::FlushNotesIfDirty() {
    return notesView_.FlushIfDirty();
}

uint64_t DashboardWindow::LoadedNotePageId() const noexcept {
    return notesView_.LoadedPageId();
}

void DashboardWindow::ClearNotesSearch() {
    notesView_.ClearSearchInput();
}

void DashboardWindow::SetScratchpadText(const std::wstring& lfText) {
    scratchpadView_.SetText(lfText);
}

void DashboardWindow::FocusTodoInput() const {
    if (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Tasks &&
        editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        SetFocus(editHwnd_);
    }
}

void DashboardWindow::UpdateState(const DashboardViewModel& viewModel) {
    const auto prevHover = viewModel_.hovered;
    const auto prevTheme = viewModel_.systemTheme;
    const int  prevDpi   = viewModel_.dpiScale;
    const auto prevTab   = viewModel_.config.dashboardTab;

    const bool tabChanged = (viewModel.config.dashboardTab != prevTab);
    if (tabChanged) {
        StopSmoothScrollTimer();
        EndActiveScrollbarDrag();
        todoScrollState_     = {};
        settingsScrollState_ = {};
    }

    viewModel_                = viewModel;
    viewModel_.hovered        = prevHover;
    viewModel_.todoScroll     = todoScrollState_.offset;
    viewModel_.settingsScroll = settingsScrollState_.offset;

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
    if (tabChanged && viewModel_.config.dashboardTab == model::DashboardTab::Scratchpad) {
        scratchpadView_.FocusBody();
    } else if (tabChanged && viewModel_.config.dashboardTab == model::DashboardTab::Daily) {
        dailyView_.FocusInput();
    }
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
                                               int                 settingsScroll,
                                               int                 todoInputLines) noexcept {
    DashboardLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int pad      = ScaleByDpi(12, dpi);
    const int sGap     = ScaleByDpi(6, dpi);
    const int cPad     = ScaleByDpi(14, dpi);
    const int cGap     = ScaleByDpi(10, dpi);
    const int maxSideW = std::max(ScaleByDpi(148, dpi), (width * 36) / 100);
    const int sidebarW = std::min(ScaleByDpi(kBaseSidebarWidth, dpi), maxSideW);

    layout.sidebarRect = {0, 0, sidebarW, height};
    layout.contentRect = {sidebarW + 1, 0, width, height};

    const int sLeft  = pad;
    const int sRight = std::max(sLeft + 60, sidebarW - pad);

    // Bottom-pinned sidebar utility controls: [Settings] + [Exit]
    const int footBtnH    = ScaleByDpi(28, dpi);
    const int exitTop     = std::max(pad, height - pad - footBtnH);
    layout.exitBtn        = {sLeft, exitTop, sRight, exitTop + footBtnH};
    const int settingsTop = std::max(pad, exitTop - sGap - footBtnH);
    layout.tabSettingsBtn = {sLeft, settingsTop, sRight, settingsTop + footBtnH};

    // Top sidebar branding & primary navigation: [Tasks (N)], [Notes (M)] [+]
    int sy = pad;
    const int brandH        = ScaleByDpi(24, dpi);
    layout.sidebarTitleRect = {sLeft, sy, sRight, sy + brandH};
    sy += brandH + ScaleByDpi(10, dpi);

    const int navBtnH       = ScaleByDpi(30, dpi);
    layout.tabTasksBtn      = {sLeft, sy, sRight, sy + navBtnH};
    sy += navBtnH + sGap;

    layout.tabDailyBtn      = {sLeft, sy, sRight, sy + navBtnH};
    sy += navBtnH + sGap;

    layout.tabScratchpadBtn = {sLeft, sy, sRight, sy + navBtnH};
    sy += navBtnH + sGap;

    const int addBtnW  = ScaleByDpi(30, dpi);
    layout.newNoteBtn  = {sRight - addBtnW, sy, sRight, sy + navBtnH};
    layout.tabNotesBtn = {sLeft, sy, std::max<int>(sLeft + 40, layout.newNoteBtn.left - sGap), sy + navBtnH};
    sy += navBtnH + ScaleByDpi(10, dpi);

    // Merged Pages list & search occupies the middle of the unified Application Sidebar
    const int pagesBottom = settingsTop - ScaleByDpi(10, dpi);
    if (pagesBottom - sy >= ScaleByDpi(72, dpi)) {
        layout.sidebarNotesBounds = {sLeft, sy, sRight, pagesBottom};
    }

    // Right main content pane
    const int cLeft  = layout.contentRect.left + cPad;
    const int cRight = std::max(cLeft + 60, width - cPad);
    int       cy     = cPad;

    const int hdrH = ScaleByDpi(24, dpi);
    if (activeTab == model::DashboardTab::Tasks) {
        const int clearW    = ScaleByDpi(82, dpi);
        layout.todoClearBtn = {cRight - clearW, cy, cRight, cy + hdrH};
        layout.headerRect   = {cLeft, cy, std::max<int>(cLeft + 40, layout.todoClearBtn.left - cGap), cy + hdrH};
    } else {
        layout.headerRect = {cLeft, cy, cRight, cy + hdrH};
    }
    cy += hdrH + cGap;

    const int contentBottom = std::max(cy + ScaleByDpi(60, dpi), height - cPad);
    layout.notesBounds      = {cLeft, cPad, cRight, contentBottom};

    // Tasks tab layout: full-height multi-line checklist above bottom direct input
    {
        const int clampedLines = std::clamp(todoInputLines, 1, kMaxTodoInputLines);
        const int baseInputH   = ScaleByDpi(32, dpi);
        const int extraLineH   = ScaleByDpi(18, dpi);
        const int inputH       = baseInputH + (clampedLines - 1) * extraLineH;
        const int acceptW      = ScaleByDpi(38, dpi);
        const int inputBottom  = contentBottom;
        const int inputTop     = std::max<int>(cy + ScaleByDpi(48, dpi), inputBottom - inputH);

        layout.todoListRect  = {cLeft, cy, cRight, std::max<int>(cy + ScaleByDpi(40, dpi), inputTop - cGap)};
        layout.todoInputBox  = {cLeft, inputTop, cRight - acceptW - ScaleByDpi(6, dpi), inputBottom};
        const int editPadX   = ScaleByDpi(8, dpi);
        const int editPadY   = ScaleByDpi(6, dpi);
        layout.todoEditRect  = {layout.todoInputBox.left + editPadX,
                                layout.todoInputBox.top + editPadY,
                                layout.todoInputBox.right - editPadX,
                                layout.todoInputBox.bottom - editPadY};
        layout.todoAcceptBtn = {cRight - acceptW, inputBottom - baseInputH, cRight, inputBottom};
    }

    // Scrollable Settings tab layout: all 11 Widget + Notepad customization cards
    if (activeTab == model::DashboardTab::Settings) {
        const int scrollBarSpace = ScrollHelper::TrackHitWidthPx(dpi) + ScaleByDpi(4, dpi);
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

        const int totalH = 12 * cardH + 11 * cardGap;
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
        sty += cardH + cardGap;

        // 8. Notepad Auto-Save (On 1.5s | Manual Only)
        layout.cardNotesAutoSave   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblNotesAutoSave    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                         = layout.lblNotesAutoSave.bottom + btnGap;
        layout.btnNotesAutoSaveOn  = {inL, by, inL + halfW, by + btnH};
        layout.btnNotesAutoSaveOff = {inL + halfW + btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 9. Notepad Word Wrap (Wrap Lines | No Wrap)
        layout.cardNotesWrap   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblNotesWrap    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                     = layout.lblNotesWrap.bottom + btnGap;
        layout.btnNotesWrapOn  = {inL, by, inL + halfW, by + btnH};
        layout.btnNotesWrapOff = {inL + halfW + btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 10. Notepad Editor Font (Segoe UI | Monospace)
        layout.cardNotesFont     = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblNotesFont      = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                       = layout.lblNotesFont.bottom + btnGap;
        layout.btnNotesFontSegoe = {inL, by, inL + halfW, by + btnH};
        layout.btnNotesFontMono  = {inL + halfW + btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 11. Notepad Font Size (9pt | 10pt | 12pt)
        layout.cardNotesSize  = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblNotesSize   = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                    = layout.lblNotesSize.bottom + btnGap;
        layout.btnNotesSize9  = {inL, by, inL + thirdW, by + btnH};
        layout.btnNotesSize10 = {inL + thirdW + btnGap, by, inL + 2 * thirdW + btnGap, by + btnH};
        layout.btnNotesSize12 = {inL + 2 * thirdW + 2 * btnGap, by, inR, by + btnH};
        sty += cardH + cardGap;

        // 12. Notepad Markdown Formatting (Formatted | Plain Text)
        layout.cardNotesMarkdown   = {cardLeft, sty, cardRight, sty + cardH};
        layout.lblNotesMarkdown    = {inL, sty + cardPad, inR, sty + cardPad + lblH};
        by                         = layout.lblNotesMarkdown.bottom + btnGap;
        layout.btnNotesMarkdownOn  = {inL, by, inL + halfW, by + btnH};
        layout.btnNotesMarkdownOff = {inL + halfW + btnGap, by, inR, by + btnH};
    }

    return layout;
}

std::vector<DashboardTodoRowRects> DashboardWindow::ComputeTodoRows(
    const RECT&                        listRect,
    const std::vector<todo::TodoItem>& items,
    int                                scrollOffset,
    int                                dpi,
    int*                               outTotalHeight) {
    std::vector<DashboardTodoRowRects> rows;
    const int                          listH = listRect.bottom - listRect.top;
    if (items.empty() || listH <= 0) {
        if (outTotalHeight != nullptr) {
            *outTotalHeight = 0;
        }
        return rows;
    }

    const int padX      = ScaleByDpi(8, dpi);
    const int padY      = ScaleByDpi(4, dpi);
    const int rowGap    = ScaleByDpi(2, dpi);
    const int checkSize = ScaleByDpi(16, dpi);
    const int delSize   = ScaleByDpi(20, dpi);
    const int scrollW   = ScrollHelper::TrackHitWidthPx(dpi) + ScaleByDpi(2, dpi);
    const int rowRight  = std::max<int>(listRect.left + 60, listRect.right - scrollW);
    const int textLeft  = listRect.left + padX + checkSize + ScaleByDpi(8, dpi);
    const int delLeft   = rowRight - delSize - ScaleByDpi(4, dpi);
    const int textW     = std::max<int>(40, delLeft - ScaleByDpi(4, dpi) - textLeft);

    std::vector<int> heights;
    heights.reserve(items.size());
    int contentH = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        const int rh = EstimateTodoRowHeight(items[i].text, textW, dpi);
        heights.push_back(rh);
        contentH += rh;
        if (i + 1 < items.size()) {
            contentH += rowGap;
        }
    }
    const int totalH = contentH + 2 * padY;
    if (outTotalHeight != nullptr) {
        *outTotalHeight = totalH;
    }

    const int maxScroll     = std::max(0, totalH - listH);
    const int clampedScroll = std::clamp(scrollOffset, 0, maxScroll);

    int y = listRect.top + padY - clampedScroll;
    for (size_t i = 0; i < items.size(); ++i) {
        const int rowH      = heights[i];
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH + rowGap;

        if (rowBottom <= listRect.top + 2 || rowTop >= listRect.bottom - 2) {
            continue;
        }

        DashboardTodoRowRects r{};
        r.itemId    = items[i].id;
        r.rowRect   = {listRect.left + 2,
                       std::max<int>(rowTop, listRect.top + 2),
                       rowRight,
                       std::min<int>(rowBottom, listRect.bottom - 2)};
        const int cy = rowTop + ScaleByDpi(18, dpi);
        r.checkRect = {listRect.left + padX,
                       cy - checkSize / 2,
                       listRect.left + padX + checkSize,
                       cy - checkSize / 2 + checkSize};
        r.deleteBtn = {delLeft,
                       cy - delSize / 2,
                       rowRight - ScaleByDpi(4, dpi),
                       cy - delSize / 2 + delSize};
        r.textRect  = {textLeft,
                       rowTop + ScaleByDpi(8, dpi),
                       delLeft - ScaleByDpi(4, dpi),
                       rowBottom - ScaleByDpi(8, dpi)};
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
    if (PointInRect(x, y, layout.tabDailyBtn)) return {DashboardAction::SelectTabDaily, 0};
    if (PointInRect(x, y, layout.tabScratchpadBtn)) return {DashboardAction::SelectTabScratchpad, 0};
    if (PointInRect(x, y, layout.tabNotesBtn)) return {DashboardAction::SelectTabNotes, 0};
    if (PointInRect(x, y, layout.newNoteBtn)) return {DashboardAction::NotesNewPage, 0};
    if (PointInRect(x, y, layout.tabSettingsBtn)) return {DashboardAction::SelectTabSettings, 0};
    if (PointInRect(x, y, layout.exitBtn)) return {DashboardAction::Exit, 0};

    if (activeTab == model::DashboardTab::Notes ||
        activeTab == model::DashboardTab::Scratchpad ||
        activeTab == model::DashboardTab::Daily) {
        return {};
    }

    if (activeTab == model::DashboardTab::Tasks) {
        if (PointInRect(x, y, layout.todoClearBtn)) return {DashboardAction::TodoClearCompleted, 0};
        if (PointInRect(x, y, layout.todoAcceptBtn)) return {DashboardAction::TodoAcceptInput, 0};
        if (PointInRect(x, y, layout.todoListRect)) {
            for (const auto& row : todoRows) {
                if (PointInRect(x, y, row.deleteBtn)) {
                    return {DashboardAction::TodoDeleteItem, row.itemId};
                }
                if (PointInRect(x, y, row.checkRect)) {
                    return {DashboardAction::TodoToggleItem, row.itemId};
                }
                if (PointInRect(x, y, row.rowRect)) {
                    return {DashboardAction::TodoHoverRow, row.itemId};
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
    if (PointInRect(x, y, layout.btnNotesAutoSaveOn)) return {DashboardAction::NotesAutoSaveOn, 0};
    if (PointInRect(x, y, layout.btnNotesAutoSaveOff)) return {DashboardAction::NotesAutoSaveOff, 0};
    if (PointInRect(x, y, layout.btnNotesWrapOn)) return {DashboardAction::NotesWordWrapOn, 0};
    if (PointInRect(x, y, layout.btnNotesWrapOff)) return {DashboardAction::NotesWordWrapOff, 0};
    if (PointInRect(x, y, layout.btnNotesFontSegoe)) return {DashboardAction::NotesFontSegoe, 0};
    if (PointInRect(x, y, layout.btnNotesFontMono)) return {DashboardAction::NotesFontMono, 0};
    if (PointInRect(x, y, layout.btnNotesSize9)) return {DashboardAction::NotesFontSize9, 0};
    if (PointInRect(x, y, layout.btnNotesSize10)) return {DashboardAction::NotesFontSize10, 0};
    if (PointInRect(x, y, layout.btnNotesSize12)) return {DashboardAction::NotesFontSize12, 0};
    if (PointInRect(x, y, layout.btnNotesMarkdownOn)) return {DashboardAction::NotesMarkdownOn, 0};
    if (PointInRect(x, y, layout.btnNotesMarkdownOff)) return {DashboardAction::NotesMarkdownOff, 0};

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

int DashboardWindow::ComputeTodoTotalHeight(int /*dpi*/) const noexcept {
    return todoTotalHeight_;
}

RECT DashboardWindow::ComputeTodoScrollViewport(int dpi) const noexcept {
    const int pad = ScaleByDpi(4, dpi);
    return RECT{layout_.todoListRect.left + 2,
                layout_.todoListRect.top + pad,
                layout_.todoListRect.right - ScaleByDpi(2, dpi),
                std::max<int>(layout_.todoListRect.top + pad + 1, layout_.todoListRect.bottom - pad)};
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

    layout_ = ComputeLayout(rc.right - rc.left,
                            rc.bottom - rc.top,
                            dpi,
                            viewModel_.config.dashboardTab,
                            settingsScrollState_.offset,
                            todoInputLines_);

    if (viewModel_.config.dashboardTab == model::DashboardTab::Settings) {
        const int viewH = std::max<int>(1, layout_.settingsViewport.bottom - layout_.settingsViewport.top);
        ScrollHelper::ClampState(settingsScrollState_, viewH, layout_.settingsTotalHeight);
        if (viewModel_.settingsScroll != settingsScrollState_.offset) {
            viewModel_.settingsScroll = settingsScrollState_.offset;
            layout_                   = ComputeLayout(rc.right - rc.left,
                                                      rc.bottom - rc.top,
                                                      dpi,
                                                      viewModel_.config.dashboardTab,
                                                      settingsScrollState_.offset,
                                                      todoInputLines_);
        }
        settingsScrollbar_ = ScrollHelper::ComputeMetrics(
            layout_.settingsViewport,
            layout_.settingsTotalHeight,
            settingsScrollState_.offset,
            dpi,
            settingsScrollState_.hovered || settingsScrollState_.dragging);
    } else {
        settingsScrollbar_ = {};
    }

    if (viewModel_.todos != nullptr) {
        const RECT todoVp = ComputeTodoScrollViewport(dpi);
        const int  vpH    = std::max<int>(1, todoVp.bottom - todoVp.top);
        todoRows_ = ComputeTodoRows(
            layout_.todoListRect, *viewModel_.todos, todoScrollState_.offset, dpi, &todoTotalHeight_);
        ScrollHelper::ClampState(todoScrollState_, vpH, todoTotalHeight_);
        if (viewModel_.todoScroll != todoScrollState_.offset) {
            viewModel_.todoScroll = todoScrollState_.offset;
            todoRows_             = ComputeTodoRows(layout_.todoListRect,
                                                    *viewModel_.todos,
                                                    todoScrollState_.offset,
                                                    dpi,
                                                    &todoTotalHeight_);
        }
        todoScrollbar_ = ScrollHelper::ComputeMetrics(
            todoVp,
            todoTotalHeight_,
            todoScrollState_.offset,
            dpi,
            todoScrollState_.hovered || todoScrollState_.dragging);
    } else {
        todoRows_.clear();
        todoTotalHeight_ = 0;
        todoScrollbar_   = {};
    }
    viewModel_.todoInputLines = todoInputLines_;
}

void DashboardWindow::SyncTodoInputLines() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }
    const int lineCount =
        std::clamp<int>(static_cast<int>(SendMessageW(editHwnd_, EM_GETLINECOUNT, 0, 0)),
                        1,
                        kMaxTodoInputLines);
    if (lineCount != todoInputLines_) {
        todoInputLines_           = lineCount;
        viewModel_.todoInputLines = todoInputLines_;
        if (visible_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
            RecalculateLayout();
            SyncEditControlVisibility();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DashboardWindow::SyncEditControlVisibility() {
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        const bool shouldShow =
            (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Tasks);
        if (!shouldShow) {
            if (editVisible_) {
                ShowWindow(editHwnd_, SW_HIDE);
                editVisible_ = false;
            }
        } else {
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
    }

    const bool showSidebarPages = visible_;
    const bool showNotesEditor =
        (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Notes);
    notesView_.UpdateView(viewModel_.notes,
                          layout_.sidebarNotesBounds,
                          layout_.notesBounds,
                          showSidebarPages,
                          showNotesEditor);

    const bool showScratchpadEditor =
        (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Scratchpad);
    scratchpadView_.UpdateView(viewModel_.scratchpad, layout_.notesBounds, showScratchpadEditor);

    const bool showDailyView =
        (visible_ && viewModel_.config.dashboardTab == model::DashboardTab::Daily);
    dailyView_.UpdateView(viewModel_.daily, layout_.notesBounds, showDailyView);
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
    SyncTodoInputLines();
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
    const DashboardLayout  layout = ComputeLayout(width,
                                                  height,
                                                  dpi,
                                                  viewModel.config.dashboardTab,
                                                  viewModel.settingsScroll,
                                                  viewModel.todoInputLines);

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
    size_t activeDailyCount = 0;
    if (viewModel.daily.scheduledTasks != nullptr) {
        for (const auto& dt : *viewModel.daily.scheduledTasks) {
            if (dt.enabled) {
                ++activeDailyCount;
            }
        }
    }
    const std::wstring tasksTabLabel = L"Tasks (" + std::to_wstring(pendingCount) + L")";
    const std::wstring dailyTabLabel = L"Daily (" + std::to_wstring(activeDailyCount) + L")";
    const std::wstring notesTabLabel =
        L"Notes (" + std::to_wstring(viewModel.totalNotesCount) + L")";

    drawBtn(layout.tabTasksBtn,
            tasksTabLabel.c_str(),
            viewModel.config.dashboardTab == model::DashboardTab::Tasks,
            DashboardAction::SelectTabTasks);

    drawBtn(layout.tabDailyBtn,
            dailyTabLabel.c_str(),
            viewModel.config.dashboardTab == model::DashboardTab::Daily,
            DashboardAction::SelectTabDaily);

    drawBtn(layout.tabScratchpadBtn,
            L"Scratchpad",
            viewModel.config.dashboardTab == model::DashboardTab::Scratchpad,
            DashboardAction::SelectTabScratchpad);

    drawBtn(layout.tabNotesBtn,
            notesTabLabel.c_str(),
            viewModel.config.dashboardTab == model::DashboardTab::Notes,
            DashboardAction::SelectTabNotes);

    drawBtn(layout.newNoteBtn,
            L"+",
            false,
            DashboardAction::NotesNewPage);

    drawBtn(layout.tabSettingsBtn,
            L"Settings",
            viewModel.config.dashboardTab == model::DashboardTab::Settings,
            DashboardAction::SelectTabSettings);
    drawBtn(layout.exitBtn, L"Exit", false, DashboardAction::Exit, true);

    // Always paint merged Pages list inside the unified Application Sidebar;
    // paint the minimalist Text Page editor on the right when Notes tab is active.
    NotesViewModel notesVm = viewModel.notes;
    notesVm.systemTheme    = viewModel.systemTheme;
    notesVm.dpiScale       = dpi;
    const bool showEditor  = (viewModel.config.dashboardTab == model::DashboardTab::Notes);
    notesView_.PaintToDc(
        memDc, layout.sidebarNotesBounds, layout.notesBounds, true, showEditor, notesVm);

    if (viewModel.config.dashboardTab == model::DashboardTab::Notes) {
        // Notes editor already painted above
    } else if (viewModel.config.dashboardTab == model::DashboardTab::Scratchpad) {
        ScratchpadViewModel spVm = viewModel.scratchpad;
        spVm.systemTheme         = viewModel.systemTheme;
        spVm.dpiScale            = dpi;
        scratchpadView_.PaintToDc(memDc, layout.notesBounds, true, spVm);
    } else if (viewModel.config.dashboardTab == model::DashboardTab::Daily) {
        DailyScheduleViewModel dVm = viewModel.daily;
        dVm.systemTheme            = viewModel.systemTheme;
        dVm.dpiScale               = dpi;
        dailyView_.PaintToDc(memDc, layout.notesBounds, true, dVm);
    } else if (viewModel.config.dashboardTab == model::DashboardTab::Tasks) {
        // Content header + right-aligned Clear Done button
        SelectObject(memDc, titleFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT hdrRc = layout.headerRect;
        DrawTextW(memDc, L"Tasks", -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        drawBtn(layout.todoClearBtn, L"Clear Done", false, DashboardAction::TodoClearCompleted);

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
                      L"No tasks yet. Type a task below and press Enter (Shift+Enter for new line).",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_WORDBREAK);
        } else {
            const int savedTodoDc = SaveDC(memDc);
            IntersectClipRect(memDc,
                              layout.todoListRect.left + 1,
                              layout.todoListRect.top + 1,
                              layout.todoListRect.right - 1,
                              layout.todoListRect.bottom - 1);

            int        todoTotalH = 0;
            const auto rows       = ComputeTodoRows(
                layout.todoListRect, *viewModel.todos, viewModel.todoScroll, dpi, &todoTotalH);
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
                    ((viewModel.hovered.action == DashboardAction::TodoHoverRow ||
                      viewModel.hovered.action == DashboardAction::TodoToggleItem ||
                      viewModel.hovered.action == DashboardAction::TodoDeleteItem) &&
                     viewModel.hovered.itemId == row.itemId);
                const bool checkHovered =
                    (viewModel.hovered.action == DashboardAction::TodoToggleItem &&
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
                    DrawRoundedPanel(memDc,
                                     row.checkRect,
                                     checkRadius,
                                     checkHovered ? pal.buttonBg : pal.background,
                                     checkHovered ? pal.accent : pal.textSecondary);
                }

                RECT txtRc = row.textRect;
                if (itemPtr->dailyScheduleId != 0) {
                    const int badgeW  = ScaleByDpi(13, dpi);
                    RECT      badgeRc = {txtRc.left,
                                         txtRc.top,
                                         std::min<int>(txtRc.right, txtRc.left + badgeW),
                                         txtRc.top + ScaleByDpi(18, dpi)};
                    SelectObject(memDc, labelFont_);
                    SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.accent);
                    DrawTextW(memDc, L"\x21BB", -1, &badgeRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    txtRc.left = std::min<int>(txtRc.right, txtRc.left + badgeW + ScaleByDpi(2, dpi));
                }
                SelectObject(memDc, itemPtr->completed ? strikeFont_ : smallFont_);
                SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.textPrimary);
                DrawTextW(memDc,
                          itemPtr->text.c_str(),
                          -1,
                          &txtRc,
                          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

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

            // Draggable Windows 11 Fluent scrollbar for Tasks list
            const int  todoPadY  = ScaleByDpi(4, dpi);
            const RECT todoVp    = {layout.todoListRect.left + 2,
                                    layout.todoListRect.top + todoPadY,
                                    layout.todoListRect.right - ScaleByDpi(2, dpi),
                                    std::max<int>(layout.todoListRect.top + todoPadY + 1,
                                                  layout.todoListRect.bottom - todoPadY)};
            const bool todoSbExp = viewModel.todoScrollbarHovered || viewModel.todoScrollbarDragging;
            const ScrollbarMetrics todoSb = ScrollHelper::ComputeMetrics(
                todoVp, todoTotalH, viewModel.todoScroll, dpi, todoSbExp);
            ScrollHelper::PaintScrollbar(memDc,
                                         todoSb,
                                         pal.buttonBg,
                                         pal.textSecondary,
                                         pal.accent,
                                         todoSbExp,
                                         viewModel.todoScrollbarDragging);

            RestoreDC(memDc, savedTodoDc);
        }
    } else {
        // Content header for Settings tab
        SelectObject(memDc, titleFont_);
        SetTextColor(memDc, pal.textPrimary);
        RECT hdrRc = layout.headerRect;
        DrawTextW(memDc,
                  L"Widget & Notepad Settings",
                  -1,
                  &hdrRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);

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

        drawCardLabel(layout.cardNotesAutoSave, layout.lblNotesAutoSave, L"Notepad Auto-Save");
        drawBtn(layout.btnNotesAutoSaveOn, L"On (1.5s)", cfg.notesAutoSave, DashboardAction::NotesAutoSaveOn);
        drawBtn(layout.btnNotesAutoSaveOff, L"Manual Only", !cfg.notesAutoSave, DashboardAction::NotesAutoSaveOff);

        drawCardLabel(layout.cardNotesWrap, layout.lblNotesWrap, L"Notepad Word Wrap");
        drawBtn(layout.btnNotesWrapOn, L"Wrap Lines", cfg.notesWordWrap, DashboardAction::NotesWordWrapOn);
        drawBtn(layout.btnNotesWrapOff, L"No Wrap", !cfg.notesWordWrap, DashboardAction::NotesWordWrapOff);

        drawCardLabel(layout.cardNotesFont, layout.lblNotesFont, L"Notepad Editor Font");
        drawBtn(layout.btnNotesFontSegoe, L"Segoe UI", !cfg.notesMonospace, DashboardAction::NotesFontSegoe);
        drawBtn(layout.btnNotesFontMono, L"Monospace", cfg.notesMonospace, DashboardAction::NotesFontMono);

        drawCardLabel(layout.cardNotesSize, layout.lblNotesSize, L"Notepad Font Size");
        drawBtn(layout.btnNotesSize9, L"Small (9pt)", cfg.notesFontSizePt == 9, DashboardAction::NotesFontSize9);
        drawBtn(layout.btnNotesSize10, L"Medium (10pt)", cfg.notesFontSizePt == 10, DashboardAction::NotesFontSize10);
        drawBtn(layout.btnNotesSize12, L"Large (12pt)", cfg.notesFontSizePt == 12, DashboardAction::NotesFontSize12);

        drawCardLabel(layout.cardNotesMarkdown, layout.lblNotesMarkdown, L"Notepad Markdown");
        drawBtn(layout.btnNotesMarkdownOn, L"Formatted", cfg.notesMarkdown, DashboardAction::NotesMarkdownOn);
        drawBtn(layout.btnNotesMarkdownOff, L"Plain Text", !cfg.notesMarkdown, DashboardAction::NotesMarkdownOff);

        RestoreDC(memDc, savedDc);

        // Draggable Windows 11 Fluent scrollbar on the right edge of Settings viewport
        const bool setSbExp = viewModel.settingsScrollbarHovered || viewModel.settingsScrollbarDragging;
        const ScrollbarMetrics setSb = ScrollHelper::ComputeMetrics(
            layout.settingsViewport, layout.settingsTotalHeight, viewModel.settingsScroll, dpi, setSbExp);
        ScrollHelper::PaintScrollbar(memDc,
                                     setSb,
                                     pal.cardBackground,
                                     pal.textSecondary,
                                     pal.accent,
                                     setSbExp,
                                     viewModel.settingsScrollbarDragging);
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

void DashboardWindow::StartSmoothScrollTimer() {
    if (!scrollTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        if (SetTimer(hwnd_, kTimerSmoothScroll, ScrollHelper::kSmoothScrollIntervalMs, nullptr) != 0) {
            scrollTimerActive_ = true;
        }
    }
}

void DashboardWindow::StopSmoothScrollTimer() noexcept {
    if (scrollTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kTimerSmoothScroll);
    }
    scrollTimerActive_ = false;
}

void DashboardWindow::EndActiveScrollbarDrag() noexcept {
    bool wasDragging = false;
    if (todoScrollState_.dragging) {
        ScrollHelper::EndDrag(todoScrollState_);
        wasDragging = true;
    }
    if (settingsScrollState_.dragging) {
        ScrollHelper::EndDrag(settingsScrollState_);
        wasDragging = true;
    }
    notesView_.HandleCaptureLost();
    dailyView_.HandleCaptureLost();
    if (wasDragging) {
        if (hwnd_ != nullptr && GetCapture() == hwnd_) {
            ReleaseCapture();
        }
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            RecalculateLayout();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DashboardWindow::UpdateHover(int x, int y) {
    const bool nextTodoSb =
        (viewModel_.config.dashboardTab == model::DashboardTab::Tasks) &&
        (todoScrollState_.dragging ||
         ScrollHelper::HitTest(x, y, todoScrollbar_) != ScrollbarHit::None);
    const bool nextSetSb =
        (viewModel_.config.dashboardTab == model::DashboardTab::Settings) &&
        (settingsScrollState_.dragging ||
         ScrollHelper::HitTest(x, y, settingsScrollbar_) != ScrollbarHit::None);

    const DashboardHitResult next =
        (nextTodoSb || nextSetSb)
            ? DashboardHitResult{}
            : HitTest(x, y, viewModel_.config.dashboardTab, layout_, todoRows_);

    const bool sbChanged =
        (nextTodoSb != todoScrollState_.hovered) || (nextSetSb != settingsScrollState_.hovered);
    if (next.action != viewModel_.hovered.action || next.itemId != viewModel_.hovered.itemId ||
        sbChanged) {
        viewModel_.hovered           = next;
        todoScrollState_.hovered     = nextTodoSb;
        settingsScrollState_.hovered = nextSetSb;
        if (sbChanged) {
            RecalculateLayout();
        }
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DashboardWindow::HandleWheelRaw(int rawWheelDelta) {
    if (rawWheelDelta == 0) {
        return;
    }
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;

    ScrollWheelResult res{};
    if (viewModel_.config.dashboardTab == model::DashboardTab::Tasks) {
        if (viewModel_.todos == nullptr || todoScrollState_.dragging) {
            return;
        }
        const RECT todoVp = ComputeTodoScrollViewport(dpi);
        const int  vpH    = std::max<int>(1, todoVp.bottom - todoVp.top);
        const int  totalH = ComputeTodoTotalHeight(dpi);
        res = ScrollHelper::ApplyWheelDelta(todoScrollState_, rawWheelDelta, vpH, totalH, dpi);
        viewModel_.todoScroll = todoScrollState_.offset;
    } else if (viewModel_.config.dashboardTab == model::DashboardTab::Settings) {
        if (settingsScrollState_.dragging) {
            return;
        }
        const int viewH = std::max<int>(1, layout_.settingsViewport.bottom - layout_.settingsViewport.top);
        res = ScrollHelper::ApplyWheelDelta(
            settingsScrollState_, rawWheelDelta, viewH, layout_.settingsTotalHeight, dpi);
        viewModel_.settingsScroll = settingsScrollState_.offset;
    } else {
        return;
    }

    if (res.needAnimation) {
        StartSmoothScrollTimer();
    } else if (std::abs(rawWheelDelta) < WHEEL_DELTA) {
        StopSmoothScrollTimer();
    }

    if (res.changed) {
        RecalculateLayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        UpdateWindow(hwnd_);
    }
}

LRESULT CALLBACK DashboardWindow::EditSubclassProc(HWND   hwnd,
                                                   UINT   msg,
                                                   WPARAM wParam,
                                                   LPARAM lParam) {
    auto* self = reinterpret_cast<DashboardWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr && msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (shiftDown) {
                SendMessageW(hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\r\n"));
                self->SyncTodoInputLines();
                return 0;
            }
            PostMessageW(self->hwnd_, kMsgCommitTodo, 0, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            SetWindowTextW(hwnd, L"");
            self->SyncTodoInputLines();
            return 0;
        }
    }
    if (self != nullptr && msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        return 0;
    }
    if (self != nullptr && msg == WM_PAINT && GetWindowTextLengthW(hwnd) == 0 && GetFocus() != hwnd) {
        const LRESULT res = (self->origEditProc_ != nullptr)
                                ? CallWindowProcW(self->origEditProc_, hwnd, msg, wParam, lParam)
                                : DefWindowProcW(hwnd, msg, wParam, lParam);
        HDC dc = GetDC(hwnd);
        if (dc != nullptr) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const DashboardPalette pal = GetPaletteForTheme(self->viewModel_.systemTheme);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, pal.textSecondary);
            HGDIOBJ oldF = (self->smallFont_ != nullptr) ? SelectObject(dc, self->smallFont_) : nullptr;
            DrawTextW(dc,
                      L"Add a task... (Enter to add, Shift+Enter for new line)",
                      -1,
                      &rc,
                      DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (oldF != nullptr) SelectObject(dc, oldF);
            ReleaseDC(hwnd, dc);
        }
        return res;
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

        case WM_COMMAND:
            if (LOWORD(wParam) == kCtrlIdTodoInput && HIWORD(wParam) == EN_CHANGE) {
                SyncTodoInputLines();
                return 0;
            }
            if (notesView_.HandleCommand(wParam, lParam) ||
                scratchpadView_.HandleCommand(wParam, lParam) ||
                dailyView_.HandleCommand(wParam, lParam)) {
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_NOTIFY:
            if (notesView_.HandleNotify(lParam) || scratchpadView_.HandleNotify(lParam)) {
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_TIMER:
            if (wParam == kTimerSmoothScroll) {
                const int dpi       = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
                bool      changed   = false;
                bool      keepGoing = false;
                if (viewModel_.config.dashboardTab == model::DashboardTab::Tasks) {
                    const RECT todoVp = ComputeTodoScrollViewport(dpi);
                    const int  vpH    = std::max<int>(1, todoVp.bottom - todoVp.top);
                    keepGoing         = ScrollHelper::StepAnimation(
                        todoScrollState_, vpH, ComputeTodoTotalHeight(dpi), &changed);
                    viewModel_.todoScroll = todoScrollState_.offset;
                } else if (viewModel_.config.dashboardTab == model::DashboardTab::Settings) {
                    const int viewH =
                        std::max<int>(1, layout_.settingsViewport.bottom - layout_.settingsViewport.top);
                    keepGoing = ScrollHelper::StepAnimation(
                        settingsScrollState_, viewH, layout_.settingsTotalHeight, &changed);
                    viewModel_.settingsScroll = settingsScrollState_.offset;
                }
                if (!keepGoing) {
                    StopSmoothScrollTimer();
                }
                if (changed) {
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
                return 0;
            }
            if (notesView_.HandleTimer(wParam) || dailyView_.HandleTimer(wParam)) {
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_CTLCOLOREDIT: {
            auto*  dc       = reinterpret_cast<HDC>(wParam);
            auto*  editCtrl = reinterpret_cast<HWND>(lParam);
            HBRUSH notesBr  = nullptr;
            if (notesView_.HandleCtlColorEdit(dc, editCtrl, notesBr) ||
                scratchpadView_.HandleCtlColorEdit(dc, editCtrl, notesBr) ||
                dailyView_.HandleCtlColorEdit(dc, editCtrl, notesBr)) {
                return reinterpret_cast<LRESULT>(notesBr);
            }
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
            DashboardViewModel paintVm           = viewModel_;
            paintVm.todoInputLines               = todoInputLines_;
            paintVm.todoScroll                   = todoScrollState_.offset;
            paintVm.todoScrollbarHovered         = todoScrollState_.hovered;
            paintVm.todoScrollbarDragging        = todoScrollState_.dragging;
            paintVm.settingsScroll               = settingsScrollState_.offset;
            paintVm.settingsScrollbarHovered     = settingsScrollState_.hovered;
            paintVm.settingsScrollbarDragging    = settingsScrollState_.dragging;
            paintVm.notes.dirty                  = notesView_.IsDirty();
            paintVm.notes.stats                  = notesView_.LiveStats();
            paintVm.notes.hovered                = notesView_.Hovered();
            paintVm.notes.pagesScroll            = notesView_.PagesScroll();
            paintVm.notes.pagesScrollbarHovered  = notesView_.PagesScrollbarHovered();
            paintVm.notes.pagesScrollbarDragging = notesView_.PagesScrollbarDragging();
            paintVm.scratchpad.hasContent        = scratchpadView_.HasContent();
            paintVm.scratchpad.stats             = scratchpadView_.LiveStats();
            paintVm.scratchpad.hovered           = scratchpadView_.Hovered();
            paintVm.daily.inputLines             = dailyView_.InputLines();
            paintVm.daily.listScroll             = dailyView_.ListScroll();
            paintVm.daily.scrollbarHovered       = dailyView_.ScrollbarHovered();
            paintVm.daily.scrollbarDragging      = dailyView_.ScrollbarDragging();
            paintVm.daily.hovered                = dailyView_.Hovered();
            PaintToDc(dc, rc.right - rc.left, rc.bottom - rc.top, paintVm);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_LBUTTONDOWN: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));

            // Merged Pages scrollbar in the unified sidebar is draggable on any tab
            if (notesView_.HandleLButtonDown(x, y)) {
                return 0;
            }
            if (viewModel_.config.dashboardTab == model::DashboardTab::Daily &&
                dailyView_.HandleLButtonDown(x, y)) {
                return 0;
            }
            if (viewModel_.config.dashboardTab == model::DashboardTab::Tasks) {
                if (ScrollHelper::BeginDrag(todoScrollState_, x, y, todoScrollbar_)) {
                    StopSmoothScrollTimer();
                    viewModel_.todoScroll = todoScrollState_.offset;
                    SetCapture(hwnd);
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                    return 0;
                }
            } else if (viewModel_.config.dashboardTab == model::DashboardTab::Settings) {
                if (ScrollHelper::BeginDrag(settingsScrollState_, x, y, settingsScrollbar_)) {
                    StopSmoothScrollTimer();
                    viewModel_.settingsScroll = settingsScrollState_.offset;
                    SetCapture(hwnd);
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                    return 0;
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));

            if (todoScrollState_.dragging) {
                if ((wParam & MK_LBUTTON) == 0) {
                    EndActiveScrollbarDrag();
                    UpdateHover(x, y);
                } else if (ScrollHelper::UpdateDrag(todoScrollState_, y, todoScrollbar_)) {
                    viewModel_.todoScroll = todoScrollState_.offset;
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
                return 0;
            }
            if (settingsScrollState_.dragging) {
                if ((wParam & MK_LBUTTON) == 0) {
                    EndActiveScrollbarDrag();
                    UpdateHover(x, y);
                } else if (ScrollHelper::UpdateDrag(settingsScrollState_, y, settingsScrollbar_)) {
                    viewModel_.settingsScroll = settingsScrollState_.offset;
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
                return 0;
            }
            if (notesView_.PagesScrollbarDragging()) {
                notesView_.HandleMouseMove(x, y, wParam);
                return 0;
            }
            if (dailyView_.ScrollbarDragging()) {
                dailyView_.HandleMouseMove(x, y, wParam);
                return 0;
            }

            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize    = sizeof(tme);
                tme.dwFlags   = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            UpdateHover(x, y);
            notesView_.HandleMouseMove(x, y, wParam);
            scratchpadView_.HandleMouseMove(x, y);
            dailyView_.HandleMouseMove(x, y, wParam);
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (!todoScrollState_.dragging && !settingsScrollState_.dragging) {
                UpdateHover(-1, -1);
            }
            notesView_.HandleMouseLeave();
            scratchpadView_.HandleMouseLeave();
            dailyView_.HandleMouseLeave();
            return 0;

        case WM_MOUSEWHEEL: {
            const int rawDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (rawDelta != 0) {
                POINT pt{static_cast<short>(LOWORD(lParam)),
                         static_cast<short>(HIWORD(lParam))};
                ScreenToClient(hwnd, &pt);
                if (notesView_.HandleMouseWheel(pt.x, pt.y, rawDelta)) {
                    return 0;
                }
                if (viewModel_.config.dashboardTab == model::DashboardTab::Daily) {
                    dailyView_.HandleMouseWheel(pt.x, pt.y, rawDelta);
                    return 0;
                }
                if (viewModel_.config.dashboardTab == model::DashboardTab::Notes ||
                    viewModel_.config.dashboardTab == model::DashboardTab::Scratchpad) {
                    return DefWindowProcW(hwnd, msg, wParam, lParam);
                }
                HandleWheelRaw(rawDelta);
            }
            return 0;
        }

        case WM_LBUTTONUP: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));

            if (todoScrollState_.dragging || settingsScrollState_.dragging) {
                EndActiveScrollbarDrag();
                UpdateHover(x, y);
                return 0;
            }
            if (notesView_.PagesScrollbarDragging()) {
                notesView_.HandleLButtonUp(x, y);
                return 0;
            }
            if (dailyView_.ScrollbarDragging()) {
                dailyView_.HandleLButtonUp(x, y);
                return 0;
            }

            const DashboardHitResult hit =
                HitTest(x, y, viewModel_.config.dashboardTab, layout_, todoRows_);
            if (hit.action == DashboardAction::TodoAcceptInput) {
                CommitTodoInput();
            } else if (hit.action != DashboardAction::None &&
                       hit.action != DashboardAction::TodoHoverRow && onAction_) {
                onAction_(hit.action, hit.itemId);
            } else if (!notesView_.HandleLButtonUp(x, y)) {
                if (!scratchpadView_.HandleLButtonUp(x, y)) {
                    dailyView_.HandleLButtonUp(x, y);
                }
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            EndActiveScrollbarDrag();
            return 0;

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
