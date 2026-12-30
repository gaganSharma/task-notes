#include "tasknotes/ui/ScratchpadView.h"

#include <richedit.h>

#include <algorithm>
#include <utility>

namespace tasknotes::ui {

namespace {

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool PointInRect(int x, int y, const RECT& r) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

HFONT CreateUiFont(int pointSize, int dpi, int weight) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = weight;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    lstrcpynW(lf.lfFaceName, L"Segoe UI", LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

void DrawRoundedBox(HDC dc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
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

ScratchpadView::~ScratchpadView() {
    Shutdown();
}

bool ScratchpadView::Initialize(HWND                                 hostHwnd,
                                HINSTANCE                            instance,
                                NotesEditorControl::ShortcutCallback onShortcut,
                                ChangeCallback                       onChanged) {
    Shutdown();
    hostHwnd_   = hostHwnd;
    instance_   = instance;
    onShortcut_ = std::move(onShortcut);
    onChanged_  = std::move(onChanged);

    if (hostHwnd_ == nullptr || !IsWindow(hostHwnd_)) {
        return false;
    }

    const bool editorOk = editorCtrl_.Initialize(
        hostHwnd_, instance_, kCtrlIdBody, [this](EditorShortcut sc) {
            // Ctrl+S is intentionally a no-op: Scratchpad content is never saved to disk.
            if (sc == EditorShortcut::Save) {
                return;
            }
            if (onShortcut_) {
                onShortcut_(sc);
            }
        });
    if (editorOk) {
        RefreshLiveStats();
    }
    return editorOk;
}

void ScratchpadView::Shutdown() noexcept {
    showEditor_ = false;
    hasContent_ = false;
    editorCtrl_.Shutdown();
    DestroyFonts();
    hostHwnd_ = nullptr;
}

ScratchpadPalette ScratchpadView::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        ScratchpadPalette p{};
        p.background    = RGB(246, 247, 249);
        p.cardBg        = RGB(255, 255, 255);
        p.cardBorder    = RGB(220, 224, 230);
        p.inputBg       = RGB(255, 255, 255);
        p.textPrimary   = RGB(24, 24, 26);
        p.textSecondary = RGB(96, 98, 104);
        p.accent        = RGB(0, 103, 192);
        p.buttonBg      = RGB(236, 239, 243);
        p.buttonHover   = RGB(222, 227, 234);
        p.dangerHover   = RGB(196, 43, 28);
        return p;
    }

    ScratchpadPalette p{};
    p.background    = RGB(32, 32, 34);
    p.cardBg        = RGB(43, 43, 46);
    p.cardBorder    = RGB(60, 60, 66);
    p.inputBg       = RGB(38, 38, 42);
    p.textPrimary   = RGB(246, 246, 248);
    p.textSecondary = RGB(168, 170, 176);
    p.accent        = RGB(96, 205, 255);
    p.buttonBg      = RGB(52, 52, 56);
    p.buttonHover   = RGB(68, 68, 74);
    p.dangerHover   = RGB(180, 48, 48);
    return p;
}

ScratchpadLayout ScratchpadView::ComputeLayout(const RECT& editorBounds, int dpi) noexcept {
    ScratchpadLayout layout{};
    const int        edW = editorBounds.right - editorBounds.left;
    const int        edH = editorBounds.bottom - editorBounds.top;
    if (edW <= 0 || edH <= 0) {
        return layout;
    }

    layout.paneRect = editorBounds;
    const int eL    = editorBounds.left;
    const int eR    = std::max<int>(eL + 100, editorBounds.right);
    int       ey    = editorBounds.top;

    const int hdrH   = ScaleByDpi(26, dpi);
    const int clearW = ScaleByDpi(64, dpi);
    const int gap    = ScaleByDpi(8, dpi);

    layout.clearBtn   = {eR - clearW, ey, eR, ey + hdrH};
    layout.headerRect = {eL, ey, std::max<int>(eL + 40, layout.clearBtn.left - gap), ey + hdrH};
    ey += hdrH + gap;

    const int statusH    = ScaleByDpi(22, dpi);
    layout.statusBarRect = {
        eL, std::max<int>(ey + 20, editorBounds.bottom - statusH), eR, editorBounds.bottom};

    const int edBottom   = std::max<int>(ey + ScaleByDpi(48, dpi),
                                         layout.statusBarRect.top - ScaleByDpi(6, dpi));
    layout.editorBoxRect = {eL, ey, eR, edBottom};

    const int inset       = ScaleByDpi(2, dpi);
    layout.editorCtrlRect = {
        layout.editorBoxRect.left + inset,
        layout.editorBoxRect.top + inset,
        std::max<int>(layout.editorBoxRect.left + inset + 20, layout.editorBoxRect.right - inset),
        std::max<int>(layout.editorBoxRect.top + inset + 20, layout.editorBoxRect.bottom - inset)};

    return layout;
}

ScratchpadAction ScratchpadView::HitTest(int                     x,
                                         int                     y,
                                         const ScratchpadLayout& layout,
                                         bool                    showEditor) noexcept {
    if (!showEditor) {
        return ScratchpadAction::None;
    }
    if (PointInRect(x, y, layout.clearBtn)) {
        return ScratchpadAction::Clear;
    }
    return ScratchpadAction::None;
}

bool ScratchpadView::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }
    DestroyFonts();
    titleFont_ = CreateUiFont(11, effectiveDpi, FW_SEMIBOLD);
    labelFont_ = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    tinyFont_  = CreateUiFont(8, effectiveDpi, FW_NORMAL);
    fontDpi_   = effectiveDpi;
    return titleFont_ != nullptr && labelFont_ != nullptr;
}

void ScratchpadView::DestroyFonts() noexcept {
    auto del = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(titleFont_);
    del(labelFont_);
    del(tinyFont_);
    fontDpi_ = 0;
}

void ScratchpadView::UpdateView(const ScratchpadViewModel& viewModel,
                                const RECT&                editorBounds,
                                bool                       showEditor) {
    const ScratchpadAction prevHover = viewModel_.hovered;
    const auto             prevStats = viewModel_.stats;

    viewModel_            = viewModel;
    viewModel_.hovered    = showEditor ? prevHover : ScratchpadAction::None;
    viewModel_.hasContent = hasContent_;
    viewModel_.stats      = prevStats;
    editorBounds_         = editorBounds;
    showEditor_           = showEditor;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const ScratchpadPalette pal = GetPaletteForTheme(viewModel_.systemTheme);
    editorCtrl_.ApplyFont(viewModel_.fontSizePt, dpi, viewModel_.monospace);
    editorCtrl_.ApplyTheme(viewModel_.systemTheme, pal.inputBg, pal.textPrimary);
    editorCtrl_.SetWordWrap(viewModel_.wordWrap);

    RecalculateLayout();
    SyncChildControls();
}

void ScratchpadView::SetText(const std::wstring& lfText) {
    if (editorCtrl_.IsCreated() && editorCtrl_.GetText() == lfText) {
        return;
    }
    editorCtrl_.SetText(lfText);
    RefreshLiveStats();
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

std::wstring ScratchpadView::GetText() const {
    return editorCtrl_.GetText();
}

void ScratchpadView::ClearContent() {
    if (!hasContent_ && editorCtrl_.GetText().empty()) {
        FocusBody();
        return;
    }
    editorCtrl_.SetText(L"");
    RefreshLiveStats();
    if (onChanged_) {
        onChanged_(L"");
    }
    if (showEditor_) {
        editorCtrl_.Focus();
    }
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

bool ScratchpadView::HasContent() const noexcept {
    return hasContent_;
}

void ScratchpadView::FocusBody() const {
    if (showEditor_) {
        editorCtrl_.Focus();
    }
}

const notes::NoteTextStats& ScratchpadView::LiveStats() const noexcept {
    return viewModel_.stats;
}

ScratchpadAction ScratchpadView::Hovered() const noexcept {
    return viewModel_.hovered;
}

void ScratchpadView::RecalculateLayout() {
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    layout_       = ComputeLayout(editorBounds_, dpi);
}

void ScratchpadView::SyncChildControls() {
    if (showEditor_) {
        editorCtrl_.SetBounds(layout_.editorCtrlRect);
    }
    editorCtrl_.SetVisible(showEditor_);
}

void ScratchpadView::RefreshLiveStats() {
    viewModel_.stats      = editorCtrl_.QueryTextStats();
    hasContent_           = (viewModel_.stats.charCount > 0);
    viewModel_.hasContent = hasContent_;
}

bool ScratchpadView::HandleCommand(WPARAM wParam, LPARAM /*lParam*/) {
    const UINT ctrlId = LOWORD(wParam);
    const UINT code   = HIWORD(wParam);

    if (ctrlId == kCtrlIdBody && code == EN_CHANGE) {
        if (!editorCtrl_.IsSuppressingNotifications()) {
            const bool hadContent = hasContent_;
            RefreshLiveStats();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, &layout_.statusBarRect, FALSE);
                if (hadContent != hasContent_) {
                    InvalidateRect(hostHwnd_, &layout_.clearBtn, FALSE);
                }
            }
            if (onChanged_) {
                onChanged_(editorCtrl_.GetText());
            }
        }
        return true;
    }
    return false;
}

bool ScratchpadView::HandleNotify(LPARAM lParam) {
    const auto* nmh = reinterpret_cast<const NMHDR*>(lParam);
    if (nmh == nullptr || nmh->idFrom != kCtrlIdBody) {
        return false;
    }
    if (nmh->code == EN_SELCHANGE) {
        if (!editorCtrl_.IsSuppressingNotifications()) {
            RefreshLiveStats();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, &layout_.statusBarRect, FALSE);
            }
        }
        return true;
    }
    return false;
}

bool ScratchpadView::HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush) {
    if (editHwnd == nullptr) {
        return false;
    }
    if (editHwnd == editorCtrl_.GetHwnd() && !editorCtrl_.IsRichEdit()) {
        SetTextColor(dc, editorCtrl_.GetTextColor());
        SetBkColor(dc, editorCtrl_.GetBackgroundColor());
        outBrush = editorCtrl_.GetBackgroundBrush();
        return true;
    }
    return false;
}

bool ScratchpadView::HandleMouseMove(int x, int y) {
    if (!showEditor_) {
        return false;
    }
    const ScratchpadAction next = HitTest(x, y, layout_, showEditor_);
    if (next != viewModel_.hovered) {
        viewModel_.hovered = next;
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, &layout_.clearBtn, FALSE);
        }
        return true;
    }
    return false;
}

void ScratchpadView::HandleMouseLeave() {
    if (viewModel_.hovered != ScratchpadAction::None) {
        viewModel_.hovered = ScratchpadAction::None;
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, &layout_.clearBtn, FALSE);
        }
    }
}

bool ScratchpadView::HandleLButtonUp(int x, int y) {
    if (!showEditor_) {
        return false;
    }
    if (HitTest(x, y, layout_, showEditor_) == ScratchpadAction::Clear) {
        ClearContent();
        return true;
    }
    return false;
}

bool ScratchpadView::PaintToDc(HDC                        targetDc,
                               const RECT&                editorBounds,
                               bool                       showEditor,
                               const ScratchpadViewModel& viewModel) {
    if (targetDc == nullptr || !showEditor || editorBounds.right <= editorBounds.left ||
        editorBounds.bottom <= editorBounds.top) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const ScratchpadPalette pal        = GetPaletteForTheme(viewModel.systemTheme);
    const ScratchpadLayout  layout     = ComputeLayout(editorBounds, dpi);
    const int               btnRadius  = ScaleByDpi(6, dpi);
    const int               cardRadius = ScaleByDpi(8, dpi);

    HGDIOBJ oldFont = SelectObject(targetDc, titleFont_);
    SetBkMode(targetDc, TRANSPARENT);

    // Header title
    SetTextColor(targetDc, pal.textPrimary);
    RECT hdrRc = layout.headerRect;
    DrawTextW(targetDc, L"Scratchpad", -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Clear button
    const bool clearHovered = (viewModel.hovered == ScratchpadAction::Clear);
    const bool activeClear  = clearHovered && viewModel.hasContent;
    COLORREF   btnFill      = activeClear
                                  ? pal.dangerHover
                                  : (clearHovered ? pal.buttonHover : pal.buttonBg);
    COLORREF   btnBorder    = activeClear ? pal.dangerHover : pal.cardBorder;
    COLORREF   btnText      = activeClear
                                  ? RGB(255, 255, 255)
                                  : (viewModel.hasContent ? pal.textPrimary : pal.textSecondary);
    DrawRoundedBox(targetDc, layout.clearBtn, btnRadius, btnFill, btnBorder);
    SelectObject(targetDc, labelFont_);
    SetTextColor(targetDc, btnText);
    RECT clrRc = layout.clearBtn;
    DrawTextW(targetDc, L"Clear", -1, &clrRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Editor frame
    DrawRoundedBox(targetDc, layout.editorBoxRect, cardRadius, pal.inputBg, pal.cardBorder);

    // Bottom status bar (left: non-persistence notice, right: live caret & word/char stats)
    SelectObject(targetDc, tinyFont_);
    SetTextColor(targetDc, pal.textSecondary);
    RECT leftStatus = layout.statusBarRect;
    DrawTextW(targetDc,
              L"Temporary \x00B7 Not saved (cleared on exit)",
              -1,
              &leftStatus,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    const std::wstring rightStatus =
        L"Ln " + std::to_wstring(viewModel.stats.line) + L", Col " +
        std::to_wstring(viewModel.stats.column) + L"  \x00B7  " +
        std::to_wstring(viewModel.stats.wordCount) + L" words  \x00B7  " +
        std::to_wstring(viewModel.stats.charCount) + L" chars";
    RECT rightRc = layout.statusBarRect;
    DrawTextW(targetDc,
              rightStatus.c_str(),
              -1,
              &rightRc,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(targetDc, oldFont);
    return true;
}

} // namespace tasknotes::ui
