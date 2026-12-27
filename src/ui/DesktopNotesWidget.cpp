#include "tasknotes/ui/DesktopNotesWidget.h"

#include "tasknotes/core/Constants.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace tasknotes::ui {

namespace {

constexpr DWORD kDwmwaUseImmersiveDarkMode   = 20;
constexpr DWORD kDwmwaWindowCornerPreference = 33;
constexpr DWORD kDwmwaBorderColor            = 34;
constexpr DWORD kDwmwcpRound                 = 2;
constexpr UINT_PTR kTimerSmoothScroll        = 201;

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

int EstimateNoteRowHeight(const std::wstring& text, int textWidthPx, int dpi) noexcept {
    const int padY      = ScaleByDpi(10, dpi);
    const int lineH     = ScaleByDpi(17, dpi);
    const int minRowH   = ScaleByDpi(38, dpi);
    const int charW     = std::max(5, ScaleByDpi(7, dpi));
    const int charsLine = std::max(10, textWidthPx / charW);
    const int lines     = std::clamp(
        static_cast<int>((text.size() + static_cast<size_t>(charsLine) - 1) /
                         static_cast<size_t>(charsLine)),
        1,
        3);
    return std::max(minRowH, padY * 2 + lines * lineH);
}

} // namespace

DesktopNotesWidget::~DesktopNotesWidget() {
    Shutdown();
}

bool DesktopNotesWidget::Initialize(HINSTANCE        instance,
                                    ActionCallback   onAction,
                                    PositionCallback onPositionChanged) {
    instance_          = instance;
    onAction_          = std::move(onAction);
    onPositionChanged_ = std::move(onPositionChanged);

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
    return hwnd_ != nullptr;
}

void DesktopNotesWidget::Shutdown() noexcept {
    StopSmoothScrollTimer();
    EndScrollbarDrag();
    pressedHit_    = {};
    visible_       = false;
    trackingMouse_ = false;
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    DestroyFonts();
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

    const int  prevScroll = scroll_.offset;
    const auto prevHover  = viewModel_.hovered;
    viewModel_                   = viewModel;
    viewModel_.scrollOffset      = prevScroll;
    viewModel_.scrollbarHovered  = scroll_.hovered;
    viewModel_.scrollbarDragging = scroll_.dragging;
    viewModel_.hovered           = prevHover;

    if (!visible) {
        StopSmoothScrollTimer();
        EndScrollbarDrag();
        pressedHit_ = {};
        visible_    = false;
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
        p.windowBorder  = RGB(206, 210, 216);
        p.headerDivider = RGB(228, 230, 235);
        p.textPrimary   = RGB(24, 24, 26);
        p.textSecondary = RGB(96, 98, 104);
        p.accent        = RGB(0, 103, 192);
        p.accentText    = RGB(255, 255, 255);
        p.buttonBg      = RGB(236, 239, 243);
        p.buttonHover   = RGB(222, 227, 234);
        p.scrollTrack   = RGB(232, 234, 238);
        p.scrollThumb   = RGB(176, 180, 188);
        return p;
    }

    DesktopNotesPalette p{};
    p.background    = RGB(32, 32, 34);
    p.cardBg        = RGB(43, 43, 46);
    p.cardBorder    = RGB(58, 58, 62);
    p.windowBorder  = RGB(68, 68, 74);
    p.headerDivider = RGB(52, 52, 56);
    p.textPrimary   = RGB(245, 245, 247);
    p.textSecondary = RGB(166, 168, 174);
    p.accent        = RGB(96, 205, 255);
    p.accentText    = RGB(16, 20, 24);
    p.buttonBg      = RGB(50, 50, 54);
    p.buttonHover   = RGB(66, 66, 72);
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

DesktopNotesLayout DesktopNotesWidget::ComputeLayout(int width, int height, int dpi) noexcept {
    DesktopNotesLayout layout{};
    if (width <= 0 || height <= 0) {
        return layout;
    }

    const int pad    = ScaleByDpi(14, dpi);
    const int hdrH   = ScaleByDpi(28, dpi);
    const int btnSz  = ScaleByDpi(24, dpi);
    const int badgeW = ScaleByDpi(68, dpi);
    const int gap    = ScaleByDpi(8, dpi);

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

    const int listTop    = layout.headerRect.bottom + ScaleByDpi(10, dpi);
    const int footerBtnH = ScaleByDpi(30, dpi);
    const int footerGap  = ScaleByDpi(10, dpi);
    const int btnBottom  = std::max<int>(listTop + ScaleByDpi(44, dpi), height - pad);
    const int btnTop     = std::max<int>(listTop + ScaleByDpi(24, dpi) + footerGap, btnBottom - footerBtnH);

    layout.newNoteBtn = {pad, btnTop, width - pad, btnBottom};
    layout.listRect   = {pad, listTop, width - pad, std::max<int>(listTop + ScaleByDpi(24, dpi), btnTop - footerGap)};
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
    const std::vector<DesktopNoteRowRects>& rows) noexcept {
    if (PointInRect(x, y, layout.openDashboardBtn)) {
        return {DesktopNotesAction::OpenDashboard, 0};
    }
    if (PointInRect(x, y, layout.newNoteBtn)) {
        return {DesktopNotesAction::CreateNewNote, 0};
    }
    if (PointInRect(x, y, layout.listRect)) {
        for (const auto& row : rows) {
            if (PointInRect(x, y, row.rowRect)) {
                return {DesktopNotesAction::ToggleItem, row.itemId};
            }
        }
    }
    return {};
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
    fontDpi_ = 0;
}

void DesktopNotesWidget::RecalculateLayout() {
    if (hwnd_ == nullptr || !IsWindow(hwnd_)) {
        return;
    }
    RECT rc{};
    if (!GetClientRect(hwnd_, &rc)) {
        return;
    }
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    layout_       = ComputeLayout(rc.right - rc.left, rc.bottom - rc.top, dpi);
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
    const DesktopNotesLayout  layout         = ComputeLayout(width, height, dpi);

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
    HGDIOBJ oldFont = SelectObject(memDc, titleFont_);
    SetTextColor(memDc, pal.textPrimary);
    std::wstring titleText = viewModel.locked ? L"Tasks" : L"\x2630 Tasks";
    RECT         titleRc   = layout.titleRect;
    DrawTextW(memDc, titleText.c_str(), -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Pending count pill badge
    size_t pendingCount = 0;
    if (viewModel.items != nullptr) {
        for (const auto& item : *viewModel.items) {
            if (!item.completed) {
                ++pendingCount;
            }
        }
    }
    const int pillRadius = ScaleByDpi(10, dpi);
    DrawRoundedBox(memDc, layout.badgeRect, pillRadius, pal.cardBg, pal.cardBorder);
    SelectObject(memDc, smallFont_);
    SetTextColor(memDc, pal.accent);
    std::wstring badgeText = std::to_wstring(pendingCount) + L" left";
    RECT         badgeRc   = layout.badgeRect;
    DrawTextW(memDc, badgeText.c_str(), -1, &badgeRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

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

    // Clipped scrollable task list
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

            const bool isHovered = (viewModel.hovered.action == DesktopNotesAction::ToggleItem &&
                                    viewModel.hovered.itemId == row.itemId);
            DrawRoundedBox(memDc,
                           row.rowRect,
                           cardRadius,
                           isHovered ? pal.buttonHover : pal.cardBg,
                           isHovered ? pal.accent : pal.cardBorder);

            // Windows 11 checkbox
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
                               pal.background,
                               isHovered ? pal.accent : pal.textSecondary);
            }

            // Wrapped note text
            SelectObject(memDc, itemPtr->completed ? strikeFont_ : itemFont_);
            SetTextColor(memDc, itemPtr->completed ? pal.textSecondary : pal.textPrimary);
            RECT txtRc = row.textRect;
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

    // Subtle footer divider + bottom "New Note +" action button
    {
        HPEN    footPen    = CreatePen(PS_SOLID, 1, pal.headerDivider);
        HGDIOBJ oldFootPen = SelectObject(memDc, footPen);
        const int footDivY = layout.newNoteBtn.top - ScaleByDpi(5, dpi);
        MoveToEx(memDc, layout.newNoteBtn.left, footDivY, nullptr);
        LineTo(memDc, layout.newNoteBtn.right, footDivY);
        SelectObject(memDc, oldFootPen);
        DeleteObject(footPen);

        const bool newNoteHover = (viewModel.hovered.action == DesktopNotesAction::CreateNewNote);
        DrawRoundedBox(memDc,
                       layout.newNoteBtn,
                       ScaleByDpi(7, dpi),
                       newNoteHover ? pal.accent : pal.buttonBg,
                       newNoteHover ? pal.accent : pal.cardBorder);
        SelectObject(memDc, (buttonFont_ != nullptr) ? buttonFont_ : itemFont_);
        SetTextColor(memDc, newNoteHover ? pal.accentText : pal.textPrimary);
        RECT newNoteRc = layout.newNoteBtn;
        DrawTextW(memDc, L"New Note +", -1, &newNoteRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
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
        scroll_.dragging || (ScrollHelper::HitTest(x, y, scrollbar_) != ScrollbarHit::None);
    const DesktopNotesHitResult next =
        nextSbHover ? DesktopNotesHitResult{} : HitTest(x, y, layout_, noteRows_);

    if (next.action != viewModel_.hovered.action || next.itemId != viewModel_.hovered.itemId ||
        nextSbHover != scroll_.hovered) {
        viewModel_.hovered          = next;
        scroll_.hovered             = nextSbHover;
        viewModel_.scrollbarHovered = nextSbHover;
        const int dpi               = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
        scrollbar_                  = ScrollHelper::ComputeMetrics(
            layout_.listRect, totalContentH_, scroll_.offset, dpi, scroll_.hovered || scroll_.dragging);
        if (hwnd_ != nullptr && IsWindow(hwnd_)) {
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
    }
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
            return MA_NOACTIVATE;

        case WM_NCHITTEST:
            return HTCLIENT;

        case WM_SIZE:
            RecalculateLayout();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;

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

            // 1. Scrollbar thumb drag or click-to-jump-and-drag takes top priority.
            if (ScrollHelper::BeginDrag(scroll_, x, y, scrollbar_)) {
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

            const DesktopNotesHitResult hit = HitTest(x, y, layout_, noteRows_);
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
                const DesktopNotesHitResult hit = HitTest(x, y, layout_, noteRows_);
                if (hit.action == pressed.action && hit.itemId == pressed.itemId && onAction_) {
                    onAction_(hit.action, hit.itemId);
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
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace tasknotes::ui
