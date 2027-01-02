#include "tasknotes/ui/DesktopNotesWidget.h"

#include "tasknotes/core/Constants.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace tasknotes::ui {

namespace {

constexpr DWORD    kDwmwaUseImmersiveDarkMode   = 20;
constexpr DWORD    kDwmwaWindowCornerPreference = 33;
constexpr DWORD    kDwmwaBorderColor            = 34;
constexpr DWORD    kDwmwcpRound                 = 2;
constexpr UINT_PTR kTimerSmoothScroll           = 201;
constexpr UINT_PTR kTimerTooltipDelay           = 202;
constexpr UINT     kTooltipDelayMs              = 250;
constexpr UINT     kMsgCommitWidgetTodo         = WM_APP + 21;
constexpr UINT     kMsgCancelWidgetTodo         = WM_APP + 22;
constexpr int      kMaxWidgetTodoChars          = 4096;
constexpr int      kMaxWidgetInputLines         = 3;

bool RectsEqual(const RECT& a, const RECT& b) noexcept {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

using GetGestureInfoFn        = BOOL(WINAPI*)(HGESTUREINFO, PGESTUREINFO);
using CloseGestureInfoHandleFn = BOOL(WINAPI*)(HGESTUREINFO);

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool PointInRect(int x, int y, const RECT& r) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

HFONT CreateFluentFont(int pointSize, int dpi, int weight, BYTE strikeOut = FALSE) {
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

bool IsFontInstalled(const wchar_t* faceName) noexcept {
    HDC screenDc = GetDC(nullptr);
    if (screenDc == nullptr) {
        return false;
    }
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(lf.lfFaceName, faceName, LF_FACESIZE);
    bool found = false;
    auto cb    = [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM lp) -> int {
        *reinterpret_cast<bool*>(lp) = true;
        return 0;
    };
    EnumFontFamiliesExW(screenDc, &lf, cb, reinterpret_cast<LPARAM>(&found), 0);
    ReleaseDC(nullptr, screenDc);
    return found;
}

HFONT CreateFluentIconFont(int pointSize, int dpi) {
    const wchar_t* face = nullptr;
    if (IsFontInstalled(L"Segoe Fluent Icons")) {
        face = L"Segoe Fluent Icons";
    } else if (IsFontInstalled(L"Segoe MDL2 Assets")) {
        face = L"Segoe MDL2 Assets";
    } else {
        return nullptr;
    }

    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = FW_NORMAL;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, face, LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void DrawFluentGlyph(HDC dc, HFONT iconFont, const RECT& r, wchar_t glyph, COLORREF color) {
    if (iconFont == nullptr) {
        return;
    }
    HGDIOBJ oldF = SelectObject(dc, iconFont);
    SetTextColor(dc, color);
    wchar_t buf[2] = {glyph, L'\0'};
    RECT    tr     = r;
    DrawTextW(dc, buf, 1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, oldF);
}

void DrawRoundedBox(HDC dc, const RECT& r, int radius, COLORREF fillColor, COLORREF borderColor) {
    HBRUSH  brush    = CreateSolidBrush(fillColor);
    HPEN    pen      = CreatePen(PS_SOLID, 1, borderColor);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen   = SelectObject(dc, pen);

    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);

    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

// Crisp DPI-scaled vector icons for the right quick-access sidebar (zero external dependencies)
void DrawNewTaskIcon(HDC dc, const RECT& r, COLORREF color, int dpi) {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int pw = std::max(1, ScaleByDpi(1, dpi));
    const int s  = ScaleByDpi(6, dpi);
    const int p  = ScaleByDpi(3, dpi);

    HPEN    pen    = CreatePen(PS_SOLID, pw, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBr  = SelectObject(dc, GetStockObject(NULL_BRUSH));

    // Small checkbox top-left
    const int bx1 = cx - s;
    const int by1 = cy - s;
    const int bx2 = cx - ScaleByDpi(1, dpi);
    const int by2 = cy - ScaleByDpi(1, dpi);
    RoundRect(dc, bx1, by1, bx2, by2, ScaleByDpi(2, dpi), ScaleByDpi(2, dpi));

    // Horizontal task lines
    MoveToEx(dc, cx + ScaleByDpi(1, dpi), (by1 + by2) / 2, nullptr);
    LineTo(dc, cx + s + 1, (by1 + by2) / 2);
    MoveToEx(dc, cx - s, cy + ScaleByDpi(3, dpi), nullptr);
    LineTo(dc, cx - ScaleByDpi(1, dpi), cy + ScaleByDpi(3, dpi));

    // Bold '+' badge at bottom-right
    const int px = cx + ScaleByDpi(3, dpi);
    const int py = cy + ScaleByDpi(3, dpi);
    MoveToEx(dc, px - p, py, nullptr);
    LineTo(dc, px + p + 1, py);
    MoveToEx(dc, px, py - p, nullptr);
    LineTo(dc, px, py + p + 1);

    SelectObject(dc, oldBr);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawNewNoteIcon(HDC dc, const RECT& r, COLORREF color, int dpi) {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int pw = std::max(1, ScaleByDpi(1, dpi));
    const int hw = ScaleByDpi(5, dpi);
    const int hh = ScaleByDpi(6, dpi);
    const int fl = ScaleByDpi(3, dpi);
    const int p  = ScaleByDpi(3, dpi);

    HPEN    pen    = CreatePen(PS_SOLID, pw, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    const int left   = cx - hw - ScaleByDpi(1, dpi);
    const int right  = cx + hw - ScaleByDpi(1, dpi);
    const int top    = cy - hh;
    const int bottom = cy + hh;

    // Document outline with folded top-right corner, open bottom-right for '+' badge
    MoveToEx(dc, left, bottom, nullptr);
    LineTo(dc, left, top);
    LineTo(dc, right - fl, top);
    LineTo(dc, right, top + fl);
    LineTo(dc, right, cy);
    MoveToEx(dc, left, bottom, nullptr);
    LineTo(dc, cx, bottom);

    // Corner fold inner edges
    MoveToEx(dc, right - fl, top, nullptr);
    LineTo(dc, right - fl, top + fl);
    LineTo(dc, right, top + fl);

    // '+' badge at bottom-right
    const int px = cx + ScaleByDpi(3, dpi);
    const int py = cy + ScaleByDpi(3, dpi);
    MoveToEx(dc, px - p, py, nullptr);
    LineTo(dc, px + p + 1, py);
    MoveToEx(dc, px, py - p, nullptr);
    LineTo(dc, px, py + p + 1);

    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawScratchpadIcon(HDC dc, const RECT& r, COLORREF color, int dpi) {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int pw = std::max(1, ScaleByDpi(1, dpi));
    const int s  = ScaleByDpi(6, dpi);

    HPEN    pen    = CreatePen(PS_SOLID, pw, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    // Open pad frame (left, bottom, partial top & right)
    const int left   = cx - s;
    const int right  = cx + s - ScaleByDpi(1, dpi);
    const int top    = cy - s + ScaleByDpi(1, dpi);
    const int bottom = cy + s;
    MoveToEx(dc, cx + ScaleByDpi(1, dpi), top, nullptr);
    LineTo(dc, left, top);
    LineTo(dc, left, bottom);
    LineTo(dc, right, bottom);
    LineTo(dc, right, cy - ScaleByDpi(1, dpi));

    // Diagonal quick-write pencil stroke
    const int x1 = cx - ScaleByDpi(1, dpi);
    const int y1 = cy + ScaleByDpi(1, dpi);
    const int x2 = cx + s;
    const int y2 = cy - s;
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
    MoveToEx(dc, x1 + ScaleByDpi(1, dpi), y1 + ScaleByDpi(1, dpi), nullptr);
    LineTo(dc, x2 + ScaleByDpi(1, dpi), y2 + ScaleByDpi(1, dpi));
    // Nib tip
    MoveToEx(dc, x1 - ScaleByDpi(1, dpi), y1 + ScaleByDpi(2, dpi), nullptr);
    LineTo(dc, x1 + ScaleByDpi(1, dpi), y1);

    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

void DrawClearIcon(HDC dc, const RECT& r, COLORREF color, int dpi) {
    const int cx = (r.left + r.right) / 2;
    const int cy = (r.top + r.bottom) / 2;
    const int pw = std::max(1, ScaleByDpi(1, dpi));
    const int hw = ScaleByDpi(5, dpi);
    const int hh = ScaleByDpi(6, dpi);

    HPEN    pen    = CreatePen(PS_SOLID, pw, color);
    HGDIOBJ oldPen = SelectObject(dc, pen);

    // Lid + handle
    const int lidY = cy - ScaleByDpi(3, dpi);
    MoveToEx(dc, cx - hw, lidY, nullptr);
    LineTo(dc, cx + hw + 1, lidY);
    MoveToEx(dc, cx - ScaleByDpi(2, dpi), lidY, nullptr);
    LineTo(dc, cx - ScaleByDpi(2, dpi), cy - hh);
    LineTo(dc, cx + ScaleByDpi(2, dpi), cy - hh);
    LineTo(dc, cx + ScaleByDpi(2, dpi), lidY);

    // Bin body
    const int bodyL = cx - ScaleByDpi(4, dpi);
    const int bodyR = cx + ScaleByDpi(4, dpi);
    const int bodyB = cy + hh;
    MoveToEx(dc, bodyL, lidY, nullptr);
    LineTo(dc, bodyL + ScaleByDpi(1, dpi), bodyB);
    LineTo(dc, bodyR - ScaleByDpi(1, dpi), bodyB);
    LineTo(dc, bodyR, lidY);

    // Inner slats
    MoveToEx(dc, cx - ScaleByDpi(1, dpi), lidY + ScaleByDpi(2, dpi), nullptr);
    LineTo(dc, cx - ScaleByDpi(1, dpi), bodyB - ScaleByDpi(2, dpi));
    MoveToEx(dc, cx + ScaleByDpi(1, dpi), lidY + ScaleByDpi(2, dpi), nullptr);
    LineTo(dc, cx + ScaleByDpi(1, dpi), bodyB - ScaleByDpi(2, dpi));

    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

int EstimateNoteRowHeight(const std::wstring& text, int textWidthPx, int dpi) noexcept {
    const int padY      = ScaleByDpi(10, dpi);
    const int lineH     = ScaleByDpi(17, dpi);
    const int minRowH   = ScaleByDpi(38, dpi);
    const int charW     = std::max(5, ScaleByDpi(7, dpi));
    const int charsLine = std::max(10, textWidthPx / charW);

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
        if (totalLines >= 5) {
            totalLines = 5;
            break;
        }
        if (nl == std::wstring::npos) {
            break;
        }
        pos = nl + 1;
    }
    totalLines = std::clamp(totalLines, 1, 5);
    return std::max(minRowH, padY * 2 + totalLines * lineH);
}

} // namespace

DesktopNotesWidget::~DesktopNotesWidget() {
    Shutdown();
}

bool DesktopNotesWidget::Initialize(HINSTANCE                 instance,
                                    ActionCallback            onAction,
                                    PositionCallback          onPositionChanged,
                                    ScratchpadChangedCallback onScratchpadChanged,
                                    TodoAddCallback           onTodoAdd) {
    instance_            = instance;
    onAction_            = std::move(onAction);
    onPositionChanged_   = std::move(onPositionChanged);
    onScratchpadChanged_ = std::move(onScratchpadChanged);
    onTodoAdd_           = std::move(onTodoAdd);

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(WNDCLASSEXW);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = &DesktopNotesWidget::StaticWndProc;
    wc.hInstance     = instance;
    wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = constants::kDesktopNotesClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const DesktopNotesSizePx sz =
        ComputeSizePx(model::WidgetSizePreset::Medium, constants::kBaseDpi);

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                            constants::kDesktopNotesClassName,
                            L"TaskNotes Desktop Widget",
                            WS_POPUP | WS_CLIPCHILDREN,
                            0,
                            0,
                            sz.width,
                            sz.height,
                            nullptr,
                            nullptr,
                            instance,
                            this);
    if (hwnd_ == nullptr) {
        return false;
    }

    // Collapsible multiline inline New Task input (hidden by default; appears on demand)
    taskEditHwnd_ = CreateWindowExW(
        0,
        L"EDIT",
        L"",
        WS_CHILD | ES_LEFT | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
        0,
        0,
        100,
        22,
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCtrlIdTaskInput)),
        instance_,
        nullptr);
    if (taskEditHwnd_ != nullptr) {
        SendMessageW(taskEditHwnd_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxWidgetTodoChars), 0);
        SetWindowLongPtrW(taskEditHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        origTaskEditProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(taskEditHwnd_,
                              GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&DesktopNotesWidget::TaskEditSubclassProc)));
    }

    // Embedded in-memory Scratchpad editor (Ctrl+S intentionally ignored: never saved to disk)
    scratchpadEditor_.Initialize(hwnd_, instance_, kCtrlIdScratchpad);
    return true;
}

void DesktopNotesWidget::Shutdown() noexcept {
    StopSmoothScrollTimer();
    EndScrollbarDrag();
    DestroyTooltipWindow();
    scratchpadEditor_.Shutdown();
    if (taskEditHwnd_ != nullptr && IsWindow(taskEditHwnd_)) {
        if (origTaskEditProc_ != nullptr) {
            SetWindowLongPtrW(
                taskEditHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origTaskEditProc_));
            origTaskEditProc_ = nullptr;
        }
        DestroyWindow(taskEditHwnd_);
    }
    taskEditHwnd_       = nullptr;
    taskInputVisible_   = false;
    taskInputLines_     = 1;
    taskEditShown_      = false;
    lastTaskEditRect_   = {0, 0, 0, 0};
    lastTaskEditFont_   = nullptr;
    pressedHit_         = {};
    visible_            = false;
    trackingMouse_      = false;
    appliedActivatable_ = false;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    DestroyTaskInputBrush();
    DestroyFonts();
}

void DesktopNotesWidget::EnsureTaskInputBrush(COLORREF bgColor) {
    if (taskInputBrush_ != nullptr && taskInputBrushClr_ == bgColor) {
        return;
    }
    DestroyTaskInputBrush();
    taskInputBrush_    = CreateSolidBrush(bgColor);
    taskInputBrushClr_ = bgColor;
}

void DesktopNotesWidget::DestroyTaskInputBrush() noexcept {
    if (taskInputBrush_ != nullptr) {
        DeleteObject(taskInputBrush_);
        taskInputBrush_    = nullptr;
        taskInputBrushClr_ = CLR_INVALID;
    }
}

void DesktopNotesWidget::SyncTaskInputControl() {
    if (taskEditHwnd_ == nullptr || !IsWindow(taskEditHwnd_)) {
        return;
    }
    const bool shouldShow =
        (visible_ && viewModel_.viewMode == WidgetViewMode::Tasks && taskInputVisible_);
    if (!shouldShow) {
        if (taskEditShown_) {
            ShowWindow(taskEditHwnd_, SW_HIDE);
            taskEditShown_ = false;
        }
        return;
    }

    if (itemFont_ != nullptr && lastTaskEditFont_ != itemFont_) {
        SendMessageW(taskEditHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(itemFont_), TRUE);
        lastTaskEditFont_ = itemFont_;
    }
    if (!RectsEqual(lastTaskEditRect_, layout_.taskEditRect)) {
        SetWindowPos(taskEditHwnd_,
                     nullptr,
                     layout_.taskEditRect.left,
                     layout_.taskEditRect.top,
                     std::max<int>(20, layout_.taskEditRect.right - layout_.taskEditRect.left),
                     std::max<int>(16, layout_.taskEditRect.bottom - layout_.taskEditRect.top),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        lastTaskEditRect_ = layout_.taskEditRect;
    }
    if (!taskEditShown_) {
        ShowWindow(taskEditHwnd_, SW_SHOW);
        taskEditShown_ = true;
    }
}

void DesktopNotesWidget::SyncTaskInputLines() {
    if (taskEditHwnd_ == nullptr || !IsWindow(taskEditHwnd_)) {
        return;
    }
    const int lines =
        std::clamp<int>(static_cast<int>(SendMessageW(taskEditHwnd_, EM_GETLINECOUNT, 0, 0)),
                        1,
                        kMaxWidgetInputLines);
    if (lines != taskInputLines_) {
        taskInputLines_           = lines;
        viewModel_.taskInputLines = taskInputLines_;
        if (visible_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
            RecalculateLayout();
            SyncTaskInputControl();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DesktopNotesWidget::ShowTaskInput() {
    if (viewModel_.viewMode != WidgetViewMode::Tasks) {
        viewModel_.viewMode = WidgetViewMode::Tasks;
    }
    taskInputVisible_           = true;
    viewModel_.taskInputVisible = true;
    viewModel_.taskInputLines   = taskInputLines_;
    HideTooltip();
    ApplyActivationStyle(true);
    RecalculateLayout();
    SyncScratchpadEditor();
    SyncTaskInputControl();
    if (visible_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        SetForegroundWindow(hwnd_);
        if (taskEditHwnd_ != nullptr && IsWindow(taskEditHwnd_)) {
            SetFocus(taskEditHwnd_);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void DesktopNotesWidget::HideTaskInput(bool clearText) {
    if (clearText && taskEditHwnd_ != nullptr && IsWindow(taskEditHwnd_)) {
        SetWindowTextW(taskEditHwnd_, L"");
        taskInputLines_ = 1;
    }
    const bool wasVisible       = taskInputVisible_;
    taskInputVisible_           = false;
    viewModel_.taskInputVisible = false;
    viewModel_.taskInputLines   = taskInputLines_;
    HideTooltip();
    ApplyActivationStyle(viewModel_.viewMode == WidgetViewMode::Scratchpad);
    SyncTaskInputControl();
    if (wasVisible && hwnd_ != nullptr && IsWindow(hwnd_)) {
        RecalculateLayout();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void DesktopNotesWidget::ToggleTaskInput() {
    if (taskInputVisible_) {
        HideTaskInput(true);
    } else {
        ShowTaskInput();
    }
}

bool DesktopNotesWidget::IsTaskInputVisible() const noexcept {
    return taskInputVisible_;
}

void DesktopNotesWidget::CommitTaskInput() {
    std::wstring buf;
    if (taskEditHwnd_ != nullptr && IsWindow(taskEditHwnd_)) {
        const int len = GetWindowTextLengthW(taskEditHwnd_);
        if (len > 0) {
            buf.resize(static_cast<size_t>(len + 1), L'\0');
            GetWindowTextW(taskEditHwnd_, buf.data(), len + 1);
            buf.resize(static_cast<size_t>(len));
        }
    }
    HideTaskInput(true);
    if (!buf.empty() && onTodoAdd_) {
        onTodoAdd_(buf);
    }
}

void DesktopNotesWidget::ApplyActivationStyle(bool allowActivate) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_) || appliedActivatable_ == allowActivate) {
        return;
    }
    LONG_PTR exStyle = GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    if (allowActivate) {
        exStyle &= ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
    } else {
        exStyle |= static_cast<LONG_PTR>(WS_EX_NOACTIVATE);
    }
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, exStyle);
    appliedActivatable_ = allowActivate;
}

void DesktopNotesWidget::SyncScratchpadEditor() {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    const bool showEd = (visible_ && viewModel_.viewMode == WidgetViewMode::Scratchpad);
    if (showEd) {
        const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
        const model::SystemTheme effectiveTheme =
            ResolveEffectiveTheme(viewModel_.themeMode, viewModel_.systemTheme);
        const DesktopNotesPalette pal = GetPaletteForTheme(effectiveTheme);
        scratchpadEditor_.ApplyFont(viewModel_.notesFontSizePt, dpi, viewModel_.notesMonospace);
        scratchpadEditor_.ApplyTheme(effectiveTheme, pal.inputBg, pal.textPrimary);
        scratchpadEditor_.SetWordWrap(viewModel_.notesWordWrap);
        scratchpadEditor_.SetBounds(layout_.scratchpadCtrlRect);
    }
    scratchpadEditor_.SetVisible(showEd);
}

void DesktopNotesWidget::SetScratchpadText(const std::wstring& lfText) {
    if (scratchpadEditor_.IsCreated() && scratchpadEditor_.GetText() != lfText) {
        scratchpadEditor_.SetText(lfText);
    }
    viewModel_.scratchpadHasContent = !lfText.empty();
    if (hwnd_ != nullptr && IsWindow(hwnd_) && viewModel_.viewMode == WidgetViewMode::Scratchpad) {
        InvalidateRect(hwnd_, &layout_.btnClearScratchpad, FALSE);
    }
}

std::wstring DesktopNotesWidget::GetScratchpadText() const {
    return scratchpadEditor_.GetText();
}

void DesktopNotesWidget::FocusScratchpad() const {
    if (visible_ && viewModel_.viewMode == WidgetViewMode::Scratchpad && hwnd_ != nullptr &&
        IsWindow(hwnd_)) {
        SetForegroundWindow(hwnd_);
        scratchpadEditor_.Focus();
    }
}

void DesktopNotesWidget::ApplyWindowLayerOwner(bool topmost) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    appliedTopmost_ = topmost;
    if (topmost) {
        SetWindowLongPtrW(hwnd_, GWLP_HWNDPARENT, 0);
    } else {
        // Owning against Progman keeps the top-level window on the desktop layer
        // and prevents Win+D (Show Desktop) from minimizing/hiding it on Windows 10 & 11.
        HWND progman = FindWindowW(L"Progman", nullptr);
        if (progman != nullptr) {
            SetWindowLongPtrW(hwnd_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(progman));
        }
    }
}

void DesktopNotesWidget::RebindDesktopOwner() {
    if (!visible_ || hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    ApplyWindowLayerOwner(viewModel_.topmost);
    SetWindowPos(hwnd_,
                 viewModel_.topmost ? HWND_TOPMOST : HWND_BOTTOM,
                 0,
                 0,
                 0,
                 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void DesktopNotesWidget::ApplyDwmAndLayerStyle(model::SystemTheme effectiveTheme,
                                               uint8_t            opacityPct) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }

    const BOOL  dark    = (effectiveTheme == model::SystemTheme::Dark) ? TRUE : FALSE;
    const DWORD corners = kDwmwcpRound;
    const DesktopNotesPalette pal = GetPaletteForTheme(effectiveTheme);
    const COLORREF borderColor    = pal.windowBorder;

    DwmSetWindowAttribute(hwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(hwnd_, kDwmwaWindowCornerPreference, &corners, sizeof(corners));
    DwmSetWindowAttribute(hwnd_, kDwmwaBorderColor, &borderColor, sizeof(borderColor));

    SetLayeredWindowAttributes(hwnd_, 0, OpacityPercentToAlpha(opacityPct), LWA_ALPHA);
}

void DesktopNotesWidget::ApplyState(bool                         visible,
                                    int                          desiredX,
                                    int                          desiredY,
                                    const DesktopNotesViewModel& viewModel) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }

    const int            prevScroll = scroll_.offset;
    const auto           prevHover  = viewModel_.hovered;
    const WidgetViewMode prevMode   = viewModel_.viewMode;
    const bool           wasVisible = visible_;
    viewModel_                      = viewModel;
    viewModel_.scrollOffset         = prevScroll;
    viewModel_.scrollbarHovered     = scroll_.hovered;
    viewModel_.scrollbarDragging    = scroll_.dragging;
    viewModel_.hovered              = prevHover;
    if (viewModel_.viewMode != WidgetViewMode::Tasks && taskInputVisible_) {
        taskInputVisible_ = false;
    }
    viewModel_.taskInputVisible = taskInputVisible_;
    viewModel_.taskInputLines   = taskInputLines_;
    if (scratchpadEditor_.IsCreated()) {
        viewModel_.scratchpadHasContent = !scratchpadEditor_.GetText().empty();
    }

    if (!visible) {
        StopSmoothScrollTimer();
        EndScrollbarDrag();
        HideTooltip();
        taskInputVisible_           = false;
        viewModel_.taskInputVisible = false;
        pressedHit_                 = {};
        visible_                    = false;
        SyncTaskInputControl();
        scratchpadEditor_.SetVisible(false);
        ApplyActivationStyle(false);
        ShowWindow(hwnd_, SW_HIDE);
        return;
    }

    RECT  workArea{0, 0, 1920, 1040};
    POINT refPt{(desiredX != constants::kUnsetWindowCoord) ? desiredX : 0,
                (desiredY != constants::kUnsetWindowCoord) ? desiredY : 0};
    HMONITOR mon = (desiredX != constants::kUnsetWindowCoord && desiredY != constants::kUnsetWindowCoord)
                       ? MonitorFromPoint(refPt, MONITOR_DEFAULTTONEAREST)
                       : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (mon != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(mon, &mi)) {
            workArea = mi.rcWork;
        }
    }

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const RECT targetRect =
        ComputeWidgetRect(desiredX, desiredY, viewModel_.sizePreset, workArea, dpi);
    const model::SystemTheme effectiveTheme =
        ResolveEffectiveTheme(viewModel_.themeMode, viewModel_.systemTheme);

    ApplyWindowLayerOwner(viewModel_.topmost);
    ApplyActivationStyle(viewModel_.viewMode == WidgetViewMode::Scratchpad || taskInputVisible_);
    ApplyDwmAndLayerStyle(effectiveTheme, viewModel_.opacityPct);

    SetWindowPos(hwnd_,
                 viewModel_.topmost ? HWND_TOPMOST : HWND_BOTTOM,
                 targetRect.left,
                 targetRect.top,
                 targetRect.right - targetRect.left,
                 targetRect.bottom - targetRect.top,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    visible_ = true;
    RecalculateLayout();
    SyncScratchpadEditor();
    SyncTaskInputControl();
    if (wasVisible && prevMode != viewModel_.viewMode &&
        viewModel_.viewMode == WidgetViewMode::Scratchpad) {
        FocusScratchpad();
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool DesktopNotesWidget::IsVisible() const noexcept {
    return visible_ && hwnd_ != nullptr && IsWindowVisible(hwnd_) != 0;
}

HWND DesktopNotesWidget::GetHwnd() const noexcept {
    return hwnd_;
}

model::SystemTheme DesktopNotesWidget::ResolveEffectiveTheme(
    model::WidgetThemeMode mode,
    model::SystemTheme     systemTheme) noexcept {
    if (mode == model::WidgetThemeMode::Dark) {
        return model::SystemTheme::Dark;
    }
    if (mode == model::WidgetThemeMode::Light) {
        return model::SystemTheme::Light;
    }
    return systemTheme;
}

DesktopNotesPalette DesktopNotesWidget::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        DesktopNotesPalette p{};
        p.background    = RGB(246, 247, 249);
        p.cardBg        = RGB(255, 255, 255);
        p.cardBorder    = RGB(224, 227, 232);
        p.inputBg       = RGB(255, 255, 255);
        p.windowBorder  = RGB(206, 210, 216);
        p.headerDivider = RGB(228, 230, 235);
        p.textPrimary   = RGB(24, 24, 26);
        p.textSecondary = RGB(96, 98, 104);
        p.accent        = RGB(0, 103, 192);
        p.accentText    = RGB(255, 255, 255);
        p.buttonBg      = RGB(236, 239, 243);
        p.buttonHover   = RGB(222, 227, 234);
        p.acceptBg      = RGB(16, 124, 65);
        p.acceptHover   = RGB(24, 152, 82);
        p.dangerHover   = RGB(196, 43, 28);
        p.scrollTrack   = RGB(232, 234, 238);
        p.scrollThumb   = RGB(176, 180, 188);
        return p;
    }

    DesktopNotesPalette p{};
    p.background    = RGB(32, 32, 34);
    p.cardBg        = RGB(43, 43, 46);
    p.cardBorder    = RGB(58, 58, 62);
    p.inputBg       = RGB(38, 38, 42);
    p.windowBorder  = RGB(68, 68, 74);
    p.headerDivider = RGB(52, 52, 56);
    p.textPrimary   = RGB(245, 245, 247);
    p.textSecondary = RGB(166, 168, 174);
    p.accent        = RGB(96, 205, 255);
    p.accentText    = RGB(16, 20, 24);
    p.buttonBg      = RGB(50, 50, 54);
    p.buttonHover   = RGB(66, 66, 72);
    p.acceptBg      = RGB(16, 124, 65);
    p.acceptHover   = RGB(24, 152, 82);
    p.dangerHover   = RGB(180, 48, 48);
    p.scrollTrack   = RGB(46, 46, 50);
    p.scrollThumb   = RGB(104, 106, 112);
    return p;
}

DesktopNotesSizePx DesktopNotesWidget::ComputeSizePx(model::WidgetSizePreset preset,
                                                     int                     dpi) noexcept {
    switch (preset) {
        case model::WidgetSizePreset::Compact:
            return {ScaleByDpi(constants::kNotesCompactW, dpi),
                    ScaleByDpi(constants::kNotesCompactH, dpi)};
        case model::WidgetSizePreset::Large:
            return {ScaleByDpi(constants::kNotesLargeW, dpi),
                    ScaleByDpi(constants::kNotesLargeH, dpi)};
        case model::WidgetSizePreset::Medium:
        default:
            return {ScaleByDpi(constants::kNotesMediumW, dpi),
                    ScaleByDpi(constants::kNotesMediumH, dpi)};
    }
}

RECT DesktopNotesWidget::ComputeWidgetRect(int                     desiredX,
                                           int                     desiredY,
                                           model::WidgetSizePreset preset,
                                           const RECT&             workArea,
                                           int                     dpi) noexcept {
    const DesktopNotesSizePx sz     = ComputeSizePx(preset, dpi);
    const int                margin = ScaleByDpi(constants::kNotesEdgeMargin, dpi);
    const int                workW  = std::max<int>(workArea.right - workArea.left, 160);
    const int                workH  = std::max<int>(workArea.bottom - workArea.top, 160);
    const int                w      = std::min<int>(sz.width, workW);
    const int                h      = std::min<int>(sz.height, workH);

    const bool unset =
        (desiredX == constants::kUnsetWindowCoord || desiredY == constants::kUnsetWindowCoord);

    // Default homescreen anchor: top-right corner with clean Windows 11 edge margin.
    int x = unset ? (workArea.right - w - margin) : desiredX;
    int y = unset ? (workArea.top + margin) : desiredY;

    const int maxX = std::max<int>(workArea.left, workArea.right - w);
    const int maxY = std::max<int>(workArea.top, workArea.bottom - h);
    x              = std::clamp<int>(x, workArea.left, maxX);
    y              = std::clamp<int>(y, workArea.top, maxY);

    return RECT{x, y, x + w, y + h};
}

uint8_t DesktopNotesWidget::OpacityPercentToAlpha(uint8_t opacityPct) noexcept {
    const uint8_t clamped =
        std::clamp<uint8_t>(opacityPct, constants::kMinOpacityPct, constants::kMaxOpacityPct);
    return static_cast<uint8_t>(std::lround((static_cast<double>(clamped) * 255.0) / 100.0));
}

DesktopNotesLayout DesktopNotesWidget::ComputeLayout(int  width,
                                                     int  height,
                                                     int  dpi,
                                                     bool taskInputVisible,
                                                     int  taskInputLines) noexcept {
    DesktopNotesLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int pad      = ScaleByDpi(12, dpi);
    const int padRight = ScaleByDpi(8, dpi);
    const int hdrH     = ScaleByDpi(28, dpi);
    const int btnSz    = ScaleByDpi(24, dpi);
    const int badgeW   = ScaleByDpi(64, dpi);
    const int gap      = ScaleByDpi(8, dpi);

    layout.headerRect       = {pad, pad, width - pad, pad + hdrH};
    layout.openDashboardBtn = {width - pad - btnSz,
                               pad + (hdrH - btnSz) / 2,
                               width - pad,
                               pad + (hdrH - btnSz) / 2 + btnSz};
    layout.badgeRect        = {layout.openDashboardBtn.left - gap - badgeW,
                               pad + ScaleByDpi(3, dpi),
                               layout.openDashboardBtn.left - gap,
                               pad + hdrH - ScaleByDpi(3, dpi)};
    layout.titleRect        = {pad,
                               pad,
                               std::max<int>(pad + 40, layout.badgeRect.left - gap),
                               pad + hdrH};

    const int bodyTop    = layout.headerRect.bottom + ScaleByDpi(10, dpi);
    const int bodyBottom = std::max<int>(bodyTop + ScaleByDpi(60, dpi), height - pad);

    // Slim icon-only Right Quick-Access Sidebar adjacent to the scrollbar
    const int railBtnSz   = ScaleByDpi(28, dpi);
    const int railPadX    = ScaleByDpi(3, dpi);
    const int railW       = railBtnSz + 2 * railPadX;
    const int railGap     = ScaleByDpi(6, dpi);
    const int sidebarR    = width - padRight;
    const int sidebarL    = std::max<int>(pad + ScaleByDpi(100, dpi), sidebarR - railW);

    layout.sidebarRect     = {sidebarL, bodyTop, sidebarR, bodyBottom};
    layout.sidebarDividerX = sidebarL - railGap / 2;

    const int mainRight      = std::max<int>(pad + ScaleByDpi(80, dpi), sidebarL - railGap);
    layout.scratchpadBoxRect = {pad, bodyTop, mainRight, bodyBottom};
    const int inset          = ScaleByDpi(2, dpi);
    layout.scratchpadCtrlRect = {
        layout.scratchpadBoxRect.left + inset,
        layout.scratchpadBoxRect.top + inset,
        std::max<int>(layout.scratchpadBoxRect.left + inset + 20,
                      layout.scratchpadBoxRect.right - inset),
        std::max<int>(layout.scratchpadBoxRect.top + inset + 20,
                      layout.scratchpadBoxRect.bottom - inset)};

    if (taskInputVisible) {
        const int clampedLines = std::clamp(taskInputLines, 1, kMaxWidgetInputLines);
        const int baseInputH   = ScaleByDpi(28, dpi);
        const int extraLineH   = ScaleByDpi(16, dpi);
        const int inputH       = baseInputH + (clampedLines - 1) * extraLineH;
        const int acceptW      = ScaleByDpi(28, dpi);
        const int inGap        = ScaleByDpi(4, dpi);
        const int listGap      = ScaleByDpi(8, dpi);
        const int inputTop     = std::max<int>(bodyTop + ScaleByDpi(32, dpi), bodyBottom - inputH);

        layout.listRect      = {pad,
                                bodyTop,
                                mainRight,
                                std::max<int>(bodyTop + ScaleByDpi(24, dpi), inputTop - listGap)};
        layout.taskInputBox  = {pad,
                                inputTop,
                                std::max<int>(pad + 40, mainRight - acceptW - inGap),
                                bodyBottom};
        const int editPadX   = ScaleByDpi(6, dpi);
        const int editPadY   = ScaleByDpi(5, dpi);
        layout.taskEditRect  = {layout.taskInputBox.left + editPadX,
                                layout.taskInputBox.top + editPadY,
                                std::max<int>(layout.taskInputBox.left + editPadX + 16,
                                              layout.taskInputBox.right - editPadX),
                                std::max<int>(layout.taskInputBox.top + editPadY + 14,
                                              layout.taskInputBox.bottom - editPadY)};
        layout.taskAcceptBtn = {mainRight - acceptW, bodyBottom - baseInputH, mainRight, bodyBottom};
    } else {
        layout.listRect = {pad, bodyTop, mainRight, bodyBottom};
    }

    const int bx = sidebarL + (sidebarR - sidebarL - railBtnSz) / 2;
    int       by = bodyTop + ScaleByDpi(2, dpi);

    layout.btnNewTask = {bx, by, bx + railBtnSz, by + railBtnSz};
    by += railBtnSz + railGap;

    layout.btnNewNote = {bx, by, bx + railBtnSz, by + railBtnSz};
    by += railBtnSz + railGap;

    layout.btnToggleScratchpad = {bx, by, bx + railBtnSz, by + railBtnSz};

    const int clearTop        = std::max<int>(layout.btnToggleScratchpad.bottom + railGap,
                                              bodyBottom - railBtnSz - ScaleByDpi(2, dpi));
    layout.btnClearScratchpad = {bx, clearTop, bx + railBtnSz, clearTop + railBtnSz};
    return layout;
}

std::vector<const todo::TodoItem*> DesktopNotesWidget::FilterItems(
    const std::vector<todo::TodoItem>& items,
    bool                               showCompleted) {
    std::vector<const todo::TodoItem*> out;
    out.reserve(items.size());
    for (const auto& item : items) {
        if (showCompleted || !item.completed) {
            out.push_back(&item);
        }
    }
    return out;
}

std::vector<DesktopNoteRowRects> DesktopNotesWidget::ComputeNoteRows(
    const RECT&                               listRect,
    const std::vector<const todo::TodoItem*>& visibleItems,
    int                                       scrollOffset,
    int                                       dpi,
    int*                                      outTotalHeight) {
    std::vector<DesktopNoteRowRects> rows;
    const int                        listH = listRect.bottom - listRect.top;
    if (listH <= 0) {
        if (outTotalHeight != nullptr) {
            *outTotalHeight = 0;
        }
        return rows;
    }

    const int gapY      = ScaleByDpi(6, dpi);
    const int scrollW   = ScrollHelper::TrackHitWidthPx(dpi);
    const int checkSize = ScaleByDpi(16, dpi);
    const int innerPadX = ScaleByDpi(10, dpi);
    const int textGap   = ScaleByDpi(9, dpi);
    const int cardRight = listRect.right - scrollW - ScaleByDpi(2, dpi);
    const int textLeft  = listRect.left + innerPadX + checkSize + textGap;
    const int textW     = std::max(40, cardRight - innerPadX - textLeft);

    std::vector<int> heights;
    heights.reserve(visibleItems.size());
    int totalH = 0;
    for (size_t i = 0; i < visibleItems.size(); ++i) {
        const int rh = EstimateNoteRowHeight(visibleItems[i]->text, textW, dpi);
        heights.push_back(rh);
        totalH += rh;
        if (i + 1 < visibleItems.size()) {
            totalH += gapY;
        }
    }
    if (outTotalHeight != nullptr) {
        *outTotalHeight = totalH;
    }

    const int maxScroll     = std::max(0, totalH - listH);
    const int clampedScroll = std::clamp(scrollOffset, 0, maxScroll);

    int y = listRect.top - clampedScroll;
    for (size_t i = 0; i < visibleItems.size(); ++i) {
        const int rh        = heights[i];
        const int rowTop    = y;
        const int rowBottom = y + rh;
        y += rh + gapY;

        if (rowBottom <= listRect.top || rowTop >= listRect.bottom) {
            continue;
        }

        DesktopNoteRowRects r{};
        r.itemId    = visibleItems[i]->id;
        r.rowRect   = {listRect.left, rowTop, cardRight, rowBottom};
        const int cy = rowTop + ScaleByDpi(18, dpi);
        r.checkRect = {listRect.left + innerPadX,
                       cy - checkSize / 2,
                       listRect.left + innerPadX + checkSize,
                       cy - checkSize / 2 + checkSize};
        r.textRect  = {textLeft,
                       rowTop + ScaleByDpi(8, dpi),
                       cardRight - innerPadX,
                       rowBottom - ScaleByDpi(8, dpi)};
        rows.push_back(r);
    }
    return rows;
}

DesktopNotesHitResult DesktopNotesWidget::HitTest(
    int                                     x,
    int                                     y,
    const DesktopNotesLayout&               layout,
    const std::vector<DesktopNoteRowRects>& rows,
    WidgetViewMode                          viewMode,
    bool                                    taskInputVisible) noexcept {
    if (PointInRect(x, y, layout.openDashboardBtn)) {
        return {DesktopNotesAction::OpenDashboard, 0};
    }
    if (PointInRect(x, y, layout.btnNewTask)) {
        return {DesktopNotesAction::CreateNewTask, 0};
    }
    if (PointInRect(x, y, layout.btnNewNote)) {
        return {DesktopNotesAction::CreateNewNote, 0};
    }
    if (PointInRect(x, y, layout.btnToggleScratchpad)) {
        return {DesktopNotesAction::ToggleScratchpadMode, 0};
    }
    if (viewMode == WidgetViewMode::Scratchpad) {
        if (PointInRect(x, y, layout.btnClearScratchpad)) {
            return {DesktopNotesAction::ClearScratchpad, 0};
        }
        return {};
    }
    if (taskInputVisible && PointInRect(x, y, layout.taskAcceptBtn)) {
        return {DesktopNotesAction::AcceptTaskInput, 0};
    }
    if (PointInRect(x, y, layout.listRect)) {
        for (const auto& row : rows) {
            // Only clicking the checkbox toggles completion (prevents misclicking the task body)
            if (PointInRect(x, y, row.checkRect)) {
                return {DesktopNotesAction::ToggleItem, row.itemId};
            }
        }
    }
    return {};
}

const wchar_t* DesktopNotesWidget::GetTooltipForAction(DesktopNotesAction action,
                                                       WidgetViewMode     viewMode,
                                                       bool               taskInputVisible) noexcept {
    switch (action) {
        case DesktopNotesAction::CreateNewTask:
            return taskInputVisible ? L"Close New Task" : L"New Task";
        case DesktopNotesAction::CreateNewNote:
            return L"New Note";
        case DesktopNotesAction::ToggleScratchpadMode:
            return (viewMode == WidgetViewMode::Scratchpad) ? L"Switch to Tasks"
                                                            : L"Switch to Scratchpad";
        case DesktopNotesAction::ClearScratchpad:
            return L"Clear Scratchpad";
        case DesktopNotesAction::OpenDashboard:
            return L"Open Dashboard";
        default:
            return nullptr;
    }
}

bool DesktopNotesWidget::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }
    DestroyFonts();

    titleFont_  = CreateFluentFont(11, effectiveDpi, FW_SEMIBOLD);
    itemFont_   = CreateFluentFont(9, effectiveDpi, FW_NORMAL);
    strikeFont_ = CreateFluentFont(9, effectiveDpi, FW_NORMAL, TRUE);
    smallFont_  = CreateFluentFont(8, effectiveDpi, FW_SEMIBOLD);
    buttonFont_ = CreateFluentFont(9, effectiveDpi, FW_SEMIBOLD);
    iconFont_   = CreateFluentIconFont(11, effectiveDpi);
    fontDpi_    = effectiveDpi;
    return titleFont_ != nullptr && itemFont_ != nullptr;
}

void DesktopNotesWidget::DestroyFonts() noexcept {
    auto del = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(titleFont_);
    del(itemFont_);
    del(strikeFont_);
    del(smallFont_);
    del(buttonFont_);
    del(iconFont_);
    fontDpi_          = 0;
    lastTaskEditFont_ = nullptr;
}

void DesktopNotesWidget::RecalculateLayout() {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    RECT rc{};
    if (!GetClientRect(hwnd_, &rc)) {
        return;
    }
    const int  dpi        = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const bool showInput  = (viewModel_.viewMode == WidgetViewMode::Tasks && taskInputVisible_);
    layout_               = ComputeLayout(
        rc.right - rc.left, rc.bottom - rc.top, dpi, showInput, taskInputLines_);
    if (viewModel_.items != nullptr) {
        const auto visibleItems = FilterItems(*viewModel_.items, viewModel_.showCompleted);
        noteRows_               = ComputeNoteRows(
            layout_.listRect, visibleItems, scroll_.offset, dpi, &totalContentH_);
        const int listH = std::max<int>(1, layout_.listRect.bottom - layout_.listRect.top);
        ScrollHelper::ClampState(scroll_, listH, totalContentH_);
        if (viewModel_.scrollOffset != scroll_.offset) {
            viewModel_.scrollOffset = scroll_.offset;
            noteRows_               = ComputeNoteRows(
                layout_.listRect, visibleItems, scroll_.offset, dpi, &totalContentH_);
        }
    } else {
        noteRows_.clear();
        totalContentH_ = 0;
        ScrollHelper::ClampState(scroll_, 0, 0);
        viewModel_.scrollOffset = 0;
    }

    const bool expanded = scroll_.hovered || scroll_.dragging;
    scrollbar_ = ScrollHelper::ComputeMetrics(
        layout_.listRect, totalContentH_, scroll_.offset, dpi, expanded);
    viewModel_.scrollbarHovered  = scroll_.hovered;
    viewModel_.scrollbarDragging = scroll_.dragging;
}

bool DesktopNotesWidget::PaintToDc(HDC                          targetDc,
                                   int                          width,
                                   int                          height,
                                   const DesktopNotesViewModel& viewModel) {
    if (targetDc == nullptr || width <= 0 || height <= 0) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const model::SystemTheme  effectiveTheme = ResolveEffectiveTheme(viewModel.themeMode,
                                                                    viewModel.systemTheme);
    const DesktopNotesPalette pal            = GetPaletteForTheme(effectiveTheme);
    const bool                showTaskInput  =
        (viewModel.viewMode == WidgetViewMode::Tasks && viewModel.taskInputVisible);
    const DesktopNotesLayout  layout         = ComputeLayout(
        width, height, dpi, showTaskInput, viewModel.taskInputLines);

    // Double-buffered offscreen paint for zero flicker
    HDC     memDc  = CreateCompatibleDC(targetDc);
    HBITMAP memBmp = CreateCompatibleBitmap(targetDc, width, height);
    if (memDc == nullptr || memBmp == nullptr) {
        if (memBmp != nullptr) DeleteObject(memBmp);
        if (memDc != nullptr) DeleteDC(memDc);
        return false;
    }
    HGDIOBJ oldBmp = SelectObject(memDc, memBmp);

    // Background + crisp outer border
    HBRUSH bgBrush = CreateSolidBrush(pal.background);
    RECT   fullRc{0, 0, width, height};
    FillRect(memDc, &fullRc, bgBrush);
    DeleteObject(bgBrush);

    SetBkMode(memDc, TRANSPARENT);

    // Header: Title + lock hint when unlocked
    const bool   inScratchpadMode = (viewModel.viewMode == WidgetViewMode::Scratchpad);
    HGDIOBJ      oldFont          = SelectObject(memDc, titleFont_);
    SetTextColor(memDc, pal.textPrimary);
    const wchar_t* baseTitle = inScratchpadMode ? L"Scratchpad" : L"Tasks";
    std::wstring   titleText =
        viewModel.locked ? std::wstring(baseTitle) : (std::wstring(L"\x2630 ") + baseTitle);
    RECT titleRc = layout.titleRect;
    DrawTextW(memDc, titleText.c_str(), -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Header pill badge ("N left" in Tasks mode, "Temp" in Scratchpad mode)
    const int pillRadius = ScaleByDpi(10, dpi);
    DrawRoundedBox(memDc, layout.badgeRect, pillRadius, pal.cardBg, pal.cardBorder);
    SelectObject(memDc, smallFont_);
    if (inScratchpadMode) {
        SetTextColor(memDc, pal.textSecondary);
        RECT badgeRc = layout.badgeRect;
        DrawTextW(memDc, L"Temp", -1, &badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    } else {
        size_t pendingCount = 0;
        if (viewModel.items != nullptr) {
            for (const auto& item : *viewModel.items) {
                if (!item.completed) {
                    ++pendingCount;
                }
            }
        }
        SetTextColor(memDc, pal.accent);
        std::wstring badgeText = std::to_wstring(pendingCount) + L" left";
        RECT         badgeRc   = layout.badgeRect;
        DrawTextW(memDc, badgeText.c_str(), -1, &badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // Open Dashboard button (↗)
    const bool openHover = (viewModel.hovered.action == DesktopNotesAction::OpenDashboard);
    DrawRoundedBox(memDc,
                   layout.openDashboardBtn,
                   ScaleByDpi(6, dpi),
                   openHover ? pal.buttonHover : pal.buttonBg,
                   pal.cardBorder);
    SetTextColor(memDc, pal.textPrimary);
    RECT btnRc = layout.openDashboardBtn;
    DrawTextW(memDc, L"\x2197", -1, &btnRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Subtle header divider line
    HPEN    divPen = CreatePen(PS_SOLID, 1, pal.headerDivider);
    HGDIOBJ oldPen = SelectObject(memDc, divPen);
    const int divY = layout.headerRect.bottom + ScaleByDpi(5, dpi);
    MoveToEx(memDc, layout.headerRect.left, divY, nullptr);
    LineTo(memDc, layout.headerRect.right, divY);
    SelectObject(memDc, oldPen);
    DeleteObject(divPen);

    // Main body pane: either in-place Scratchpad frame or clipped scrollable task list
    if (inScratchpadMode) {
        DrawRoundedBox(
            memDc, layout.scratchpadBoxRect, ScaleByDpi(8, dpi), pal.inputBg, pal.cardBorder);
    } else {
        const int savedDc = SaveDC(memDc);
        IntersectClipRect(memDc,
                          layout.listRect.left,
                          layout.listRect.top,
                          layout.listRect.right,
                          layout.listRect.bottom);

        std::vector<const todo::TodoItem*> visibleItems;
        if (viewModel.items != nullptr) {
            visibleItems = FilterItems(*viewModel.items, viewModel.showCompleted);
        }

        int totalH = 0;
        const auto rows =
            ComputeNoteRows(layout.listRect, visibleItems, viewModel.scrollOffset, dpi, &totalH);

        if (visibleItems.empty()) {
            SelectObject(memDc, itemFont_);
            SetTextColor(memDc, pal.textSecondary);
            RECT emptyRc = layout.listRect;
            emptyRc.top += ScaleByDpi(24, dpi);
            DrawTextW(memDc,
                      L"All caught up \x2014 no pending tasks.\nClick \x2197 to add tasks.",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_WORDBREAK);
        } else {
            const int cardRadius  = ScaleByDpi(8, dpi);
            const int checkRadius = ScaleByDpi(4, dpi);

            for (const auto& row : rows) {
                const todo::TodoItem* itemPtr = nullptr;
                for (const auto* candidate : visibleItems) {
                    if (candidate->id == row.itemId) {
                        itemPtr = candidate;
                        break;
                    }
                }
                if (itemPtr == nullptr) {
                    continue;
                }

                const bool isCheckHovered =
                    (viewModel.hovered.action == DesktopNotesAction::ToggleItem &&
                     viewModel.hovered.itemId == row.itemId);
                DrawRoundedBox(memDc,
                               row.rowRect,
                               cardRadius,
                               pal.cardBg,
                               pal.cardBorder);

                // Windows 11 checkbox (only interactive toggle target to prevent misclicks)
                if (itemPtr->completed) {
                    DrawRoundedBox(memDc, row.checkRect, checkRadius, pal.accent, pal.accent);
                    SelectObject(memDc, smallFont_);
                    SetTextColor(memDc, pal.accentText);
                    RECT chkRc = row.checkRect;
                    DrawTextW(memDc, L"\x2713", -1, &chkRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else {
                    DrawRoundedBox(memDc,
                                   row.checkRect,
                                   checkRadius,
                                   isCheckHovered ? pal.buttonHover : pal.background,
                                   isCheckHovered ? pal.accent : pal.textSecondary);
                }

                // Wrapped note text (with subtle recurring indicator for daily scheduled tasks)
                RECT txtRc = row.textRect;
                if (itemPtr->dailyScheduleId != 0) {
                    const int badgeW  = ScaleByDpi(13, dpi);
                    RECT      badgeRc = {txtRc.left,
                                         txtRc.top,
                                         std::min<int>(txtRc.right, txtRc.left + badgeW),
                                         txtRc.top + ScaleByDpi(17, dpi)};
                    SelectObject(memDc, smallFont_);
                    SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.accent);
                    DrawTextW(memDc, L"\x21BB", -1, &badgeRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                    txtRc.left = std::min<int>(txtRc.right, txtRc.left + badgeW + ScaleByDpi(2, dpi));
                }
                SelectObject(memDc, itemPtr->completed ? strikeFont_ : itemFont_);
                SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.textPrimary);
                DrawTextW(memDc,
                          itemPtr->text.c_str(),
                          -1,
                          &txtRc,
                          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            // Interactive Windows 11 Fluent expanding scrollbar
            const bool sbExpanded = viewModel.scrollbarHovered || viewModel.scrollbarDragging;
            const ScrollbarMetrics sbMetrics = ScrollHelper::ComputeMetrics(
                layout.listRect, totalH, viewModel.scrollOffset, dpi, sbExpanded);
            ScrollHelper::PaintScrollbar(memDc,
                                         sbMetrics,
                                         pal.scrollTrack,
                                         pal.scrollThumb,
                                         pal.accent,
                                         sbExpanded,
                                         viewModel.scrollbarDragging);
        }

        RestoreDC(memDc, savedDc);

        // Collapsible bottom New Task input frame + green submit button (appears on demand)
        if (showTaskInput) {
            const int inputRadius = ScaleByDpi(6, dpi);
            DrawRoundedBox(memDc, layout.taskInputBox, inputRadius, pal.inputBg, pal.accent);

            const bool acceptHover =
                (viewModel.hovered.action == DesktopNotesAction::AcceptTaskInput);
            const COLORREF accFill = acceptHover ? pal.acceptHover : pal.acceptBg;
            DrawRoundedBox(memDc, layout.taskAcceptBtn, inputRadius, accFill, accFill);
            SelectObject(memDc, buttonFont_ != nullptr ? buttonFont_ : smallFont_);
            SetTextColor(memDc, RGB(255, 255, 255));
            RECT accRc = layout.taskAcceptBtn;
            DrawTextW(memDc, L"\x2713", -1, &accRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // Right Quick-Access Sidebar (adjacent to scrollbar, icons only)
    {
        HPEN    railDivPen    = CreatePen(PS_SOLID, 1, pal.headerDivider);
        HGDIOBJ oldRailDivPen = SelectObject(memDc, railDivPen);
        MoveToEx(memDc, layout.sidebarDividerX, layout.sidebarRect.top, nullptr);
        LineTo(memDc, layout.sidebarDividerX, layout.sidebarRect.bottom);
        SelectObject(memDc, oldRailDivPen);
        DeleteObject(railDivPen);

        const int railBtnRadius = ScaleByDpi(6, dpi);

        auto drawRailBtn = [&](const RECT&        r,
                               DesktopNotesAction act,
                               bool               active,
                               bool               danger) -> COLORREF {
            const bool hovered = (viewModel.hovered.action == act);
            COLORREF   fill    = pal.buttonBg;
            COLORREF   border  = pal.cardBorder;
            COLORREF   fg      = pal.textPrimary;
            if (danger && hovered && viewModel.scratchpadHasContent) {
                fill   = pal.dangerHover;
                border = pal.dangerHover;
                fg     = RGB(255, 255, 255);
            } else if (active) {
                fill   = pal.accent;
                border = pal.accent;
                fg     = pal.accentText;
            } else if (hovered) {
                fill   = pal.buttonHover;
                border = pal.accent;
            } else if (danger && !viewModel.scratchpadHasContent) {
                fg = pal.textSecondary;
            }
            DrawRoundedBox(memDc, r, railBtnRadius, fill, border);
            return fg;
        };

        // Native Windows 11 Segoe Fluent Icons / Win 10 Segoe MDL2 Assets (with GDI vector fallback)
        const COLORREF taskFg =
            drawRailBtn(layout.btnNewTask, DesktopNotesAction::CreateNewTask, showTaskInput, false);
        if (iconFont_ != nullptr) {
            // U+E710 Add (+) when closed, U+E711 Cancel (x) when inline task input is open
            DrawFluentGlyph(memDc, iconFont_, layout.btnNewTask, showTaskInput ? L'\xE711' : L'\xE710', taskFg);
        } else {
            DrawNewTaskIcon(memDc, layout.btnNewTask, taskFg, dpi);
        }

        const COLORREF noteFg =
            drawRailBtn(layout.btnNewNote, DesktopNotesAction::CreateNewNote, false, false);
        if (iconFont_ != nullptr) {
            // U+E8A5 Document (page with text lines) for New Note
            DrawFluentGlyph(memDc, iconFont_, layout.btnNewNote, L'\xE8A5', noteFg);
        } else {
            DrawNewNoteIcon(memDc, layout.btnNewNote, noteFg, dpi);
        }

        const bool inScratchpad = (viewModel.viewMode == WidgetViewMode::Scratchpad);
        const COLORREF spFg     = drawRailBtn(
            layout.btnToggleScratchpad, DesktopNotesAction::ToggleScratchpadMode, inScratchpad, false);
        if (iconFont_ != nullptr) {
            // U+E70B QuickNote (Scratchpad) in Tasks mode -> U+E9D5 Checklist (Tasks) in Scratchpad mode
            DrawFluentGlyph(
                memDc, iconFont_, layout.btnToggleScratchpad, inScratchpad ? L'\xE9D5' : L'\xE70B', spFg);
        } else {
            DrawScratchpadIcon(memDc, layout.btnToggleScratchpad, spFg, dpi);
        }

        if (inScratchpad) {
            const COLORREF clrFg = drawRailBtn(
                layout.btnClearScratchpad, DesktopNotesAction::ClearScratchpad, false, true);
            if (iconFont_ != nullptr) {
                // U+E74D Delete (trash bin)
                DrawFluentGlyph(memDc, iconFont_, layout.btnClearScratchpad, L'\xE74D', clrFg);
            } else {
                DrawClearIcon(memDc, layout.btnClearScratchpad, clrFg, dpi);
            }
        }
    }

    SelectObject(memDc, oldFont);

    BitBlt(targetDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);
    return true;
}

void DesktopNotesWidget::UpdateHover(int x, int y) {
    const bool nextSbHover =
        (viewModel_.viewMode == WidgetViewMode::Tasks) &&
        (scroll_.dragging || (ScrollHelper::HitTest(x, y, scrollbar_) != ScrollbarHit::None));
    const DesktopNotesHitResult next =
        nextSbHover
            ? DesktopNotesHitResult{}
            : HitTest(x, y, layout_, noteRows_, viewModel_.viewMode, taskInputVisible_);

    if (next.action != viewModel_.hovered.action || next.itemId != viewModel_.hovered.itemId ||
        nextSbHover != scroll_.hovered) {
        viewModel_.hovered          = next;
        scroll_.hovered             = nextSbHover;
        viewModel_.scrollbarHovered = nextSbHover;
        const int dpi               = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
        scrollbar_                  = ScrollHelper::ComputeMetrics(
            layout_.listRect, totalContentH_, scroll_.offset, dpi, scroll_.hovered || scroll_.dragging);

        if (GetTooltipForAction(next.action, viewModel_.viewMode, taskInputVisible_) != nullptr) {
            ScheduleTooltip(next.action);
        } else {
            HideTooltip();
        }

        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
}

void DesktopNotesWidget::ScheduleTooltip(DesktopNotesAction action) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    if (tooltipVisible_ && pendingTipAction_ == action) {
        return;
    }
    HideTooltip();
    pendingTipAction_ = action;
    if (SetTimer(hwnd_, kTimerTooltipDelay, kTooltipDelayMs, nullptr) != 0) {
        tooltipTimerActive_ = true;
    }
}

void DesktopNotesWidget::ShowTooltipForAction(DesktopNotesAction action) {
    if (hwnd_ == nullptr || !IsWindow(hwnd_) || instance_ == nullptr) {
        return;
    }
    const wchar_t* text = GetTooltipForAction(action, viewModel_.viewMode, taskInputVisible_);
    if (text == nullptr) {
        HideTooltip();
        return;
    }

    RECT anchorLocal{};
    switch (action) {
        case DesktopNotesAction::CreateNewTask:
            anchorLocal = layout_.btnNewTask;
            break;
        case DesktopNotesAction::CreateNewNote:
            anchorLocal = layout_.btnNewNote;
            break;
        case DesktopNotesAction::ToggleScratchpadMode:
            anchorLocal = layout_.btnToggleScratchpad;
            break;
        case DesktopNotesAction::ClearScratchpad:
            anchorLocal = layout_.btnClearScratchpad;
            break;
        case DesktopNotesAction::OpenDashboard:
            anchorLocal = layout_.openDashboardBtn;
            break;
        default:
            return;
    }

    if (tooltipHwnd_ == nullptr || !IsWindow(tooltipHwnd_)) {
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(WNDCLASSEXW);
        wc.lpfnWndProc   = &DesktopNotesWidget::StaticTooltipWndProc;
        wc.hInstance     = instance_;
        wc.lpszClassName = constants::kWidgetTooltipClassName;
        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return;
        }
        tooltipHwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            constants::kWidgetTooltipClassName,
            L"",
            WS_POPUP,
            0,
            0,
            10,
            10,
            hwnd_,
            nullptr,
            instance_,
            this);
        if (tooltipHwnd_ == nullptr) {
            return;
        }
    }

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);
    tooltipText_ = text;

    HDC  screenDc = GetDC(nullptr);
    RECT textRc{0, 0, 0, 0};
    if (screenDc != nullptr) {
        HGDIOBJ oldF = SelectObject(screenDc, smallFont_);
        DrawTextW(screenDc, tooltipText_.c_str(), -1, &textRc, DT_CALCRECT | DT_SINGLELINE);
        SelectObject(screenDc, oldF);
        ReleaseDC(nullptr, screenDc);
    }
    const int padX = ScaleByDpi(8, dpi);
    const int padY = ScaleByDpi(4, dpi);
    const int tipW =
        std::max<int>(ScaleByDpi(40, dpi), static_cast<int>(textRc.right - textRc.left) + 2 * padX);
    const int tipH =
        std::max<int>(ScaleByDpi(20, dpi), static_cast<int>(textRc.bottom - textRc.top) + 2 * padY);

    POINT anchorPt{anchorLocal.left, (anchorLocal.top + anchorLocal.bottom) / 2};
    ClientToScreen(hwnd_, &anchorPt);

    const int gap = ScaleByDpi(6, dpi);
    int       tx  = anchorPt.x - tipW - gap;
    int       ty  = anchorPt.y - tipH / 2;

    // Clamp inside monitor work area (flip right if near left edge)
    HMONITOR mon = MonitorFromPoint(anchorPt, MONITOR_DEFAULTTONEAREST);
    if (mon != nullptr) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(MONITORINFO);
        if (GetMonitorInfoW(mon, &mi)) {
            if (tx < mi.rcWork.left) {
                POINT anchorRight{anchorLocal.right, anchorLocal.top};
                ClientToScreen(hwnd_, &anchorRight);
                tx = anchorRight.x + gap;
            }
            tx = std::clamp<int>(tx, mi.rcWork.left, std::max<int>(mi.rcWork.left, mi.rcWork.right - tipW));
            ty = std::clamp<int>(ty, mi.rcWork.top, std::max<int>(mi.rcWork.top, mi.rcWork.bottom - tipH));
        }
    }

    const model::SystemTheme effectiveTheme =
        ResolveEffectiveTheme(viewModel_.themeMode, viewModel_.systemTheme);
    const BOOL  dark    = (effectiveTheme == model::SystemTheme::Dark) ? TRUE : FALSE;
    const DWORD corners = kDwmwcpRound;
    DwmSetWindowAttribute(tooltipHwnd_, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(tooltipHwnd_, kDwmwaWindowCornerPreference, &corners, sizeof(corners));

    SetWindowPos(tooltipHwnd_,
                 HWND_TOPMOST,
                 tx,
                 ty,
                 tipW,
                 tipH,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(tooltipHwnd_, nullptr, FALSE);
    tooltipVisible_ = true;
}

void DesktopNotesWidget::HideTooltip() noexcept {
    if (tooltipTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kTimerTooltipDelay);
    }
    tooltipTimerActive_ = false;
    pendingTipAction_   = DesktopNotesAction::None;
    if (tooltipVisible_ && tooltipHwnd_ != nullptr && IsWindow(tooltipHwnd_)) {
        ShowWindow(tooltipHwnd_, SW_HIDE);
    }
    tooltipVisible_ = false;
}

void DesktopNotesWidget::DestroyTooltipWindow() noexcept {
    HideTooltip();
    if (tooltipHwnd_ != nullptr && IsWindow(tooltipHwnd_)) {
        DestroyWindow(tooltipHwnd_);
    }
    tooltipHwnd_ = nullptr;
}

LRESULT CALLBACK DesktopNotesWidget::StaticTooltipWndProc(HWND   hwnd,
                                                          UINT   msg,
                                                          WPARAM wParam,
                                                          LPARAM lParam) {
    DesktopNotesWidget* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self     = static_cast<DesktopNotesWidget*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DesktopNotesWidget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == WM_PAINT && self != nullptr) {
        PAINTSTRUCT ps{};
        HDC         dc = BeginPaint(hwnd, &ps);
        RECT        rc{};
        GetClientRect(hwnd, &rc);
        const model::SystemTheme effectiveTheme =
            ResolveEffectiveTheme(self->viewModel_.themeMode, self->viewModel_.systemTheme);
        const DesktopNotesPalette pal = GetPaletteForTheme(effectiveTheme);

        HBRUSH bg = CreateSolidBrush(pal.cardBg);
        FillRect(dc, &rc, bg);
        DeleteObject(bg);

        HPEN    pen    = CreatePen(PS_SOLID, 1, pal.windowBorder);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBr  = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(dc, oldBr);
        SelectObject(dc, oldPen);
        DeleteObject(pen);

        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, pal.textPrimary);
        HGDIOBJ oldF = (self->smallFont_ != nullptr) ? SelectObject(dc, self->smallFont_) : nullptr;
        DrawTextW(dc, self->tooltipText_.c_str(), -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (oldF != nullptr) SelectObject(dc, oldF);

        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void DesktopNotesWidget::StartSmoothScrollTimer() {
    if (!scrollTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        if (SetTimer(hwnd_, kTimerSmoothScroll, ScrollHelper::kSmoothScrollIntervalMs, nullptr) != 0) {
            scrollTimerActive_ = true;
        }
    }
}

void DesktopNotesWidget::StopSmoothScrollTimer() noexcept {
    if (scrollTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kTimerSmoothScroll);
    }
    scrollTimerActive_ = false;
}

void DesktopNotesWidget::EndScrollbarDrag() noexcept {
    if (!scroll_.dragging) {
        return;
    }
    ScrollHelper::EndDrag(scroll_);
    viewModel_.scrollbarDragging = false;
    if (hwnd_ != nullptr && GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
        scrollbar_    = ScrollHelper::ComputeMetrics(
            layout_.listRect, totalContentH_, scroll_.offset, dpi, scroll_.hovered);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void DesktopNotesWidget::HandleWheelRaw(int rawWheelDelta) {
    if (scroll_.dragging || rawWheelDelta == 0) {
        return;
    }
    const int dpi   = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int listH = std::max<int>(1, layout_.listRect.bottom - layout_.listRect.top);
    const ScrollWheelResult res =
        ScrollHelper::ApplyWheelDelta(scroll_, rawWheelDelta, listH, totalContentH_, dpi);

    if (res.needAnimation) {
        StartSmoothScrollTimer();
    } else if (std::abs(rawWheelDelta) < WHEEL_DELTA) {
        StopSmoothScrollTimer();
    }

    if (res.changed) {
        viewModel_.scrollOffset = scroll_.offset;
        RecalculateLayout();
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdateWindow(hwnd_);
        }
    }
}

void DesktopNotesWidget::ScrollByPixelsDirect(int deltaPx) {
    StopSmoothScrollTimer();
    const int listH = std::max<int>(1, layout_.listRect.bottom - layout_.listRect.top);
    if (ScrollHelper::ScrollByPixels(scroll_, deltaPx, listH, totalContentH_)) {
        viewModel_.scrollOffset = scroll_.offset;
        RecalculateLayout();
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdateWindow(hwnd_);
        }
    }
}

bool DesktopNotesWidget::HandleGesture(LPARAM lParam) {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32 == nullptr) {
        return false;
    }
    auto getInfo = reinterpret_cast<GetGestureInfoFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "GetGestureInfo")));
    auto closeInfo = reinterpret_cast<CloseGestureInfoHandleFn>(
        reinterpret_cast<void*>(GetProcAddress(user32, "CloseGestureInfoHandle")));
    if (getInfo == nullptr || closeInfo == nullptr) {
        return false;
    }

    GESTUREINFO gi{};
    gi.cbSize = sizeof(GESTUREINFO);
    auto hgi  = reinterpret_cast<HGESTUREINFO>(lParam);
    if (!getInfo(hgi, &gi)) {
        return false;
    }

    bool handled = false;
    if (gi.dwID == GID_PAN) {
        const int y = gi.ptsLocation.y;
        if ((gi.dwFlags & GF_BEGIN) != 0) {
            panGestureActive_ = true;
            lastPanY_         = y;
        } else if (panGestureActive_) {
            const int dy = y - lastPanY_;
            lastPanY_    = y;
            if (dy != 0) {
                ScrollByPixelsDirect(-dy);
            }
        }
        if ((gi.dwFlags & GF_END) != 0) {
            panGestureActive_ = false;
        }
        handled = true;
    }

    closeInfo(hgi);
    return handled;
}

LRESULT CALLBACK DesktopNotesWidget::TaskEditSubclassProc(HWND   hwnd,
                                                          UINT   msg,
                                                          WPARAM wParam,
                                                          LPARAM lParam) {
    auto* self = reinterpret_cast<DesktopNotesWidget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr && msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (shiftDown) {
                SendMessageW(hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\r\n"));
                self->SyncTaskInputLines();
                return 0;
            }
            PostMessageW(self->hwnd_, kMsgCommitWidgetTodo, 0, 0);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            PostMessageW(self->hwnd_, kMsgCancelWidgetTodo, 0, 0);
            return 0;
        }
    }
    if (self != nullptr && msg == WM_CHAR && (wParam == VK_RETURN || wParam == VK_ESCAPE)) {
        return 0;
    }
    if (self != nullptr && msg == WM_PAINT && GetWindowTextLengthW(hwnd) == 0 && GetFocus() != hwnd) {
        const LRESULT res = (self->origTaskEditProc_ != nullptr)
                                ? CallWindowProcW(self->origTaskEditProc_, hwnd, msg, wParam, lParam)
                                : DefWindowProcW(hwnd, msg, wParam, lParam);
        HDC dc = GetDC(hwnd);
        if (dc != nullptr) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            const model::SystemTheme effectiveTheme =
                ResolveEffectiveTheme(self->viewModel_.themeMode, self->viewModel_.systemTheme);
            const DesktopNotesPalette pal = GetPaletteForTheme(effectiveTheme);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, pal.textSecondary);
            HGDIOBJ oldF =
                (self->itemFont_ != nullptr) ? SelectObject(dc, self->itemFont_) : nullptr;
            DrawTextW(dc,
                      L"New task... (Shift+Enter: line)",
                      -1,
                      &rc,
                      DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (oldF != nullptr) SelectObject(dc, oldF);
            ReleaseDC(hwnd, dc);
        }
        return res;
    }
    if (self != nullptr && self->origTaskEditProc_ != nullptr) {
        return CallWindowProcW(self->origTaskEditProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK DesktopNotesWidget::StaticWndProc(HWND   hwnd,
                                                   UINT   msg,
                                                   WPARAM wParam,
                                                   LPARAM lParam) {
    DesktopNotesWidget* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self     = static_cast<DesktopNotesWidget*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DesktopNotesWidget*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DesktopNotesWidget::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_MOUSEACTIVATE:
            if (viewModel_.viewMode == WidgetViewMode::Scratchpad || taskInputVisible_) {
                POINT pt{};
                if (GetCursorPos(&pt)) {
                    ScreenToClient(hwnd, &pt);
                    if (viewModel_.viewMode == WidgetViewMode::Scratchpad &&
                        PointInRect(pt.x, pt.y, layout_.scratchpadBoxRect)) {
                        return MA_ACTIVATE;
                    }
                    if (taskInputVisible_ && PointInRect(pt.x, pt.y, layout_.taskInputBox)) {
                        return MA_ACTIVATE;
                    }
                }
            }
            return MA_NOACTIVATE;

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && taskInputVisible_) {
                HideTaskInput(false);
            }
            return 0;

        case WM_NCHITTEST:
            return HTCLIENT;

        case WM_SIZE:
            RecalculateLayout();
            SyncScratchpadEditor();
            SyncTaskInputControl();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

        case kMsgCommitWidgetTodo:
            CommitTaskInput();
            return 0;

        case kMsgCancelWidgetTodo:
            HideTaskInput(true);
            return 0;

        case WM_COMMAND: {
            const UINT ctrlId = LOWORD(wParam);
            const UINT code   = HIWORD(wParam);
            if (ctrlId == kCtrlIdTaskInput && code == EN_CHANGE) {
                SyncTaskInputLines();
                return 0;
            }
            if (ctrlId == kCtrlIdScratchpad && code == EN_CHANGE) {
                if (!scratchpadEditor_.IsSuppressingNotifications()) {
                    const std::wstring text       = scratchpadEditor_.GetText();
                    const bool         hadContent = viewModel_.scratchpadHasContent;
                    viewModel_.scratchpadHasContent = !text.empty();
                    if (hadContent != viewModel_.scratchpadHasContent) {
                        InvalidateRect(hwnd, &layout_.btnClearScratchpad, FALSE);
                    }
                    if (onScratchpadChanged_) {
                        onScratchpadChanged_(text);
                    }
                }
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        case WM_CTLCOLOREDIT: {
            auto* dc       = reinterpret_cast<HDC>(wParam);
            auto* editCtrl = reinterpret_cast<HWND>(lParam);
            if (editCtrl != nullptr && editCtrl == taskEditHwnd_) {
                const model::SystemTheme effectiveTheme =
                    ResolveEffectiveTheme(viewModel_.themeMode, viewModel_.systemTheme);
                const DesktopNotesPalette pal = GetPaletteForTheme(effectiveTheme);
                EnsureTaskInputBrush(pal.inputBg);
                SetTextColor(dc, pal.textPrimary);
                SetBkColor(dc, pal.inputBg);
                return reinterpret_cast<LRESULT>(taskInputBrush_);
            }
            if (editCtrl != nullptr && editCtrl == scratchpadEditor_.GetHwnd() &&
                !scratchpadEditor_.IsRichEdit()) {
                SetTextColor(dc, scratchpadEditor_.GetTextColor());
                SetBkColor(dc, scratchpadEditor_.GetBackgroundColor());
                return reinterpret_cast<LRESULT>(scratchpadEditor_.GetBackgroundBrush());
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        case WM_WINDOWPOSCHANGING: {
            if (!appliedTopmost_) {
                auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
                if (wp != nullptr && (wp->flags & SWP_NOZORDER) == 0) {
                    wp->hwndInsertAfter = HWND_BOTTOM;
                }
            }
            return 0;
        }

        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC         dc = BeginPaint(hwnd, &ps);
            RECT        rc{};
            GetClientRect(hwnd, &rc);
            PaintToDc(dc, rc.right - rc.left, rc.bottom - rc.top, viewModel_);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_TIMER: {
            if (wParam == kTimerTooltipDelay) {
                if (tooltipTimerActive_) {
                    KillTimer(hwnd, kTimerTooltipDelay);
                    tooltipTimerActive_ = false;
                }
                if (pendingTipAction_ != DesktopNotesAction::None &&
                    viewModel_.hovered.action == pendingTipAction_) {
                    ShowTooltipForAction(pendingTipAction_);
                }
                return 0;
            }
            if (wParam == kTimerSmoothScroll) {
                const int listH     = std::max<int>(1, layout_.listRect.bottom - layout_.listRect.top);
                bool      changed   = false;
                const bool keepGoing =
                    ScrollHelper::StepAnimation(scroll_, listH, totalContentH_, &changed);
                if (!keepGoing) {
                    StopSmoothScrollTimer();
                }
                if (changed) {
                    viewModel_.scrollOffset = scroll_.offset;
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }

        case WM_MOUSEMOVE: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));

            if (scroll_.dragging) {
                if ((wParam & MK_LBUTTON) == 0) {
                    EndScrollbarDrag();
                    UpdateHover(x, y);
                    return 0;
                }
                if (ScrollHelper::UpdateDrag(scroll_, y, scrollbar_)) {
                    viewModel_.scrollOffset = scroll_.offset;
                    RecalculateLayout();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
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
            return 0;
        }

        case WM_MOUSELEAVE:
            trackingMouse_ = false;
            if (!scroll_.dragging) {
                UpdateHover(-1, -1);
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (viewModel_.viewMode == WidgetViewMode::Scratchpad) {
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            HandleWheelRaw(GET_WHEEL_DELTA_WPARAM(wParam));
            return 0;

        case WM_VSCROLL: {
            const int dpi   = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
            const int listH = std::max<int>(1, layout_.listRect.bottom - layout_.listRect.top);
            const int line  = ScaleByDpi(28, dpi);
            const int page  = std::max(line, (listH * 85) / 100);
            switch (LOWORD(wParam)) {
                case SB_LINEUP:     ScrollByPixelsDirect(-line); break;
                case SB_LINEDOWN:   ScrollByPixelsDirect(line); break;
                case SB_PAGEUP:     ScrollByPixelsDirect(-page); break;
                case SB_PAGEDOWN:   ScrollByPixelsDirect(page); break;
                case SB_TOP:        ScrollByPixelsDirect(-totalContentH_); break;
                case SB_BOTTOM:     ScrollByPixelsDirect(totalContentH_); break;
                default:            break;
            }
            return 0;
        }

        case WM_GESTURE:
            if (HandleGesture(lParam)) {
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_LBUTTONDOWN: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            HideTooltip();

            // 1. Scrollbar thumb drag or click-to-jump-and-drag takes top priority.
            if (viewModel_.viewMode == WidgetViewMode::Tasks &&
                ScrollHelper::BeginDrag(scroll_, x, y, scrollbar_)) {
                StopSmoothScrollTimer();
                pressedHit_                  = {};
                viewModel_.scrollOffset      = scroll_.offset;
                viewModel_.scrollbarHovered  = true;
                viewModel_.scrollbarDragging = true;
                SetCapture(hwnd);
                RecalculateLayout();
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
                return 0;
            }

            const DesktopNotesHitResult hit =
                HitTest(x, y, layout_, noteRows_, viewModel_.viewMode, taskInputVisible_);
            if (!viewModel_.locked && hit.action == DesktopNotesAction::None) {
                POINT pt{};
                GetCursorPos(&pt);
                if (DragDetect(hwnd, pt)) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    return 0;
                }
            }

            pressedHit_ = hit;
            return 0;
        }

        case WM_LBUTTONUP: {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));

            if (scroll_.dragging) {
                EndScrollbarDrag();
                UpdateHover(x, y);
                return 0;
            }

            const DesktopNotesHitResult pressed = pressedHit_;
            pressedHit_                         = {};
            if (pressed.action != DesktopNotesAction::None) {
                const DesktopNotesHitResult hit =
                    HitTest(x, y, layout_, noteRows_, viewModel_.viewMode, taskInputVisible_);
                if (hit.action == pressed.action && hit.itemId == pressed.itemId) {
                    if (hit.action == DesktopNotesAction::AcceptTaskInput) {
                        CommitTaskInput();
                    } else if (onAction_) {
                        onAction_(hit.action, hit.itemId);
                    }
                }
            }
            return 0;
        }

        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            EndScrollbarDrag();
            pressedHit_ = {};
            return 0;

        case WM_EXITSIZEMOVE: {
            if (!viewModel_.locked && onPositionChanged_) {
                RECT rc{};
                if (GetWindowRect(hwnd, &rc)) {
                    onPositionChanged_(rc.left, rc.top);
                }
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
                             appliedTopmost_ ? HWND_TOPMOST : HWND_BOTTOM,
                             suggested->left,
                             suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOACTIVATE);
            }
            RecalculateLayout();
            SyncScratchpadEditor();
            SyncTaskInputControl();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace tasknotes::ui
