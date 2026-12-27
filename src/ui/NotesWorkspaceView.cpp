#include "tasknotes/ui/NotesWorkspaceView.h"

#include "tasknotes/notes/NotesStore.h"

#include <richedit.h>

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace tasknotes::ui {

namespace {

constexpr int kBasePagesPaneW    = 196;
constexpr int kBasePageRowH      = 54;
constexpr int kMaxTitleChars     = 120;
constexpr int kMaxSearchChars    = 128;
constexpr int kAutoCollapseMinW  = 430;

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

struct ScopedSuppress {
    int& depth;
    explicit ScopedSuppress(int& d) noexcept : depth(d) { ++depth; }
    ~ScopedSuppress() noexcept { --depth; }
};

} // namespace

NotesWorkspaceView::~NotesWorkspaceView() {
    Shutdown();
}

bool NotesWorkspaceView::Initialize(HWND           hostHwnd,
                                    HINSTANCE      instance,
                                    ActionCallback onAction,
                                    SaveCallback   onSavePage,
                                    SearchCallback onSearchChanged) {
    Shutdown();
    hostHwnd_        = hostHwnd;
    instance_        = instance;
    onAction_        = std::move(onAction);
    onSavePage_      = std::move(onSavePage);
    onSearchChanged_ = std::move(onSearchChanged);

    if (hostHwnd_ == nullptr || !IsWindow(hostHwnd_)) {
        return false;
    }

    searchEditHwnd_ = CreateWindowExW(
        0,
        L"EDIT",
        L"",
        WS_CHILD | ES_LEFT | ES_AUTOHSCROLL,
        0,
        0,
        100,
        20,
        hostHwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCtrlIdSearch)),
        instance_,
        nullptr);
    if (searchEditHwnd_ != nullptr) {
        SendMessageW(searchEditHwnd_, EM_SETLIMITTEXT, kMaxSearchChars, 0);
        SetWindowLongPtrW(searchEditHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        origSearchProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(searchEditHwnd_,
                              GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&NotesWorkspaceView::SearchSubclassProc)));
    }

    titleEditHwnd_ = CreateWindowExW(
        0,
        L"EDIT",
        L"",
        WS_CHILD | ES_LEFT | ES_AUTOHSCROLL,
        0,
        0,
        100,
        22,
        hostHwnd_,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCtrlIdTitle)),
        instance_,
        nullptr);
    if (titleEditHwnd_ != nullptr) {
        SendMessageW(titleEditHwnd_, EM_SETLIMITTEXT, kMaxTitleChars, 0);
        SetWindowLongPtrW(titleEditHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        origTitleProc_ = reinterpret_cast<WNDPROC>(
            SetWindowLongPtrW(titleEditHwnd_,
                              GWLP_WNDPROC,
                              reinterpret_cast<LONG_PTR>(&NotesWorkspaceView::TitleSubclassProc)));
    }

    const bool editorOk = editorCtrl_.Initialize(
        hostHwnd_, instance_, kCtrlIdBody, [this](EditorShortcut sc) { OnShortcut(sc); });
    return searchEditHwnd_ != nullptr && titleEditHwnd_ != nullptr && editorOk;
}

void NotesWorkspaceView::Shutdown() noexcept {
    CancelAutoSaveTimer();
    StopPagesScrollTimer();
    EndPagesScrollbarDrag();
    visible_ = false;
    editorCtrl_.Shutdown();

    if (searchEditHwnd_ != nullptr && IsWindow(searchEditHwnd_)) {
        if (origSearchProc_ != nullptr) {
            SetWindowLongPtrW(
                searchEditHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origSearchProc_));
            origSearchProc_ = nullptr;
        }
        DestroyWindow(searchEditHwnd_);
    }
    searchEditHwnd_ = nullptr;

    if (titleEditHwnd_ != nullptr && IsWindow(titleEditHwnd_)) {
        if (origTitleProc_ != nullptr) {
            SetWindowLongPtrW(
                titleEditHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origTitleProc_));
            origTitleProc_ = nullptr;
        }
        DestroyWindow(titleEditHwnd_);
    }
    titleEditHwnd_ = nullptr;

    DestroyInputBrush();
    DestroyFonts();
    hostHwnd_      = nullptr;
    loadedPageId_  = 0;
    dirty_         = false;
    searchVisible_ = false;
    titleVisible_  = false;
}

NotesPalette NotesWorkspaceView::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        NotesPalette p{};
        p.background    = RGB(246, 247, 249);
        p.paneBg        = RGB(240, 242, 246);
        p.cardBg        = RGB(255, 255, 255);
        p.cardBorder    = RGB(220, 224, 230);
        p.inputBg       = RGB(255, 255, 255);
        p.textPrimary   = RGB(24, 24, 26);
        p.textSecondary = RGB(96, 98, 104);
        p.accent        = RGB(0, 103, 192);
        p.buttonBg      = RGB(236, 239, 243);
        p.buttonHover   = RGB(222, 227, 234);
        p.buttonActive  = RGB(0, 103, 192);
        p.activeText    = RGB(255, 255, 255);
        p.saveBg        = RGB(16, 124, 65);
        p.saveHover     = RGB(24, 152, 82);
        p.dangerHover   = RGB(196, 43, 28);
        p.pinColor      = RGB(194, 134, 0);
        p.unsavedColor  = RGB(194, 120, 0);
        return p;
    }

    NotesPalette p{};
    p.background    = RGB(32, 32, 34);
    p.paneBg        = RGB(28, 28, 30);
    p.cardBg        = RGB(43, 43, 46);
    p.cardBorder    = RGB(60, 60, 66);
    p.inputBg       = RGB(38, 38, 42);
    p.textPrimary   = RGB(246, 246, 248);
    p.textSecondary = RGB(168, 170, 176);
    p.accent        = RGB(96, 205, 255);
    p.buttonBg      = RGB(52, 52, 56);
    p.buttonHover   = RGB(68, 68, 74);
    p.buttonActive  = RGB(0, 103, 192);
    p.activeText    = RGB(255, 255, 255);
    p.saveBg        = RGB(16, 124, 65);
    p.saveHover     = RGB(24, 152, 82);
    p.dangerHover   = RGB(180, 48, 48);
    p.pinColor      = RGB(245, 196, 66);
    p.unsavedColor  = RGB(245, 185, 66);
    return p;
}

NotesLayout NotesWorkspaceView::ComputeLayout(const RECT& bounds,
                                              int         dpi,
                                              bool        sidebarCollapsed,
                                              bool        hasActivePage,
                                              bool        canUndoDelete,
                                              bool        hasSearchQuery) noexcept {
    NotesLayout layout{};
    const int   totalW = bounds.right - bounds.left;
    const int   totalH = bounds.bottom - bounds.top;
    if (totalW <= 0 || totalH <= 0) {
        return layout;
    }

    const int gap = ScaleByDpi(10, dpi);
    const int pad = ScaleByDpi(8, dpi);

    // Automatically collapse pages list when horizontal space is tight
    const bool showPages  = !sidebarCollapsed && (totalW >= ScaleByDpi(kAutoCollapseMinW, dpi));
    layout.sidebarVisible = showPages;

    int editorLeft = bounds.left;
    if (showPages) {
        const int maxPaneW  = std::max(ScaleByDpi(140, dpi), (totalW * 36) / 100);
        const int paneW     = std::min(ScaleByDpi(kBasePagesPaneW, dpi), maxPaneW);
        layout.pagesPaneRect = {bounds.left, bounds.top, bounds.left + paneW, bounds.bottom};
        editorLeft           = layout.pagesPaneRect.right + gap;

        const int pL = layout.pagesPaneRect.left + pad;
        const int pR = std::max<int>(pL + 40, layout.pagesPaneRect.right - pad);
        int       py = layout.pagesPaneRect.top + pad;

        const int newBtnH = ScaleByDpi(30, dpi);
        layout.newPageBtn = {pL, py, pR, py + newBtnH};
        py += newBtnH + ScaleByDpi(8, dpi);

        const int searchH    = ScaleByDpi(28, dpi);
        layout.searchBoxRect = {pL, py, pR, py + searchH};
        const int editPadX   = ScaleByDpi(7, dpi);
        const int editPadY   = ScaleByDpi(5, dpi);
        int       editRight  = pR - editPadX;
        if (hasSearchQuery) {
            const int clrSz       = ScaleByDpi(20, dpi);
            layout.clearSearchBtn = {pR - clrSz - ScaleByDpi(3, dpi),
                                     py + (searchH - clrSz) / 2,
                                     pR - ScaleByDpi(3, dpi),
                                     py + (searchH - clrSz) / 2 + clrSz};
            editRight             = std::max<int>(pL + editPadX + 20, layout.clearSearchBtn.left - 4);
        }
        layout.searchEditRect = {pL + editPadX, py + editPadY, editRight, py + searchH - editPadY};
        py += searchH + ScaleByDpi(8, dpi);

        int listBottom = layout.pagesPaneRect.bottom - pad;
        if (canUndoDelete) {
            const int bannerH       = ScaleByDpi(26, dpi);
            layout.undoDeleteBanner = {pL, listBottom - bannerH, pR, listBottom};
            listBottom              = layout.undoDeleteBanner.top - ScaleByDpi(6, dpi);
        }

        layout.pagesListRect = {pL, py, pR, std::max<int>(py + ScaleByDpi(40, dpi), listBottom)};
    }

    // Right Notepad editor pane
    layout.editorPaneRect = {editorLeft, bounds.top, bounds.right, bounds.bottom};
    const int eL          = layout.editorPaneRect.left;
    const int eR          = std::max<int>(eL + 100, layout.editorPaneRect.right);
    int       ey          = layout.editorPaneRect.top;

    // Editor toolbar: [≡] [Title Edit ...] [★] [Wrap] [Save] [×]
    const int barH     = ScaleByDpi(32, dpi);
    const int btnGap   = ScaleByDpi(6, dpi);
    const int toggleW  = ScaleByDpi(30, dpi);
    const int pinW     = ScaleByDpi(30, dpi);
    const int wrapW    = ScaleByDpi(48, dpi);
    const int saveW    = ScaleByDpi(52, dpi);
    const int delW     = ScaleByDpi(28, dpi);

    layout.toggleSidebarBtn = {eL, ey, eL + toggleW, ey + barH};

    if (hasActivePage) {
        int rx                 = eR;
        layout.deleteActiveBtn = {rx - delW, ey, rx, ey + barH};
        rx                     = layout.deleteActiveBtn.left - btnGap;

        layout.saveBtn = {rx - saveW, ey, rx, ey + barH};
        rx             = layout.saveBtn.left - btnGap;

        layout.wrapBtn = {rx - wrapW, ey, rx, ey + barH};
        rx             = layout.wrapBtn.left - btnGap;

        layout.pinBtn = {rx - pinW, ey, rx, ey + barH};
        rx            = layout.pinBtn.left - btnGap;

        const int titleLeft = layout.toggleSidebarBtn.right + btnGap;
        layout.titleBoxRect = {titleLeft, ey, std::max<int>(titleLeft + 60, rx), ey + barH};

        const int tPadX      = ScaleByDpi(8, dpi);
        const int tPadY      = ScaleByDpi(6, dpi);
        layout.titleEditRect = {layout.titleBoxRect.left + tPadX,
                                layout.titleBoxRect.top + tPadY,
                                std::max<int>(layout.titleBoxRect.left + tPadX + 20,
                                              layout.titleBoxRect.right - tPadX),
                                layout.titleBoxRect.bottom - tPadY};
    } else {
        // When sidebar is collapsed and no page exists, offer "+ New Page" in top bar
        if (!showPages) {
            const int newW    = ScaleByDpi(108, dpi);
            layout.newPageBtn = {layout.toggleSidebarBtn.right + btnGap,
                                 ey,
                                 std::min<int>(eR, layout.toggleSidebarBtn.right + btnGap + newW),
                                 ey + barH};
        }
    }

    ey += barH + ScaleByDpi(8, dpi);

    const int statusH    = ScaleByDpi(22, dpi);
    layout.statusBarRect = {eL, std::max<int>(ey + 20, bounds.bottom - statusH), eR, bounds.bottom};

    const int edBottom   = std::max<int>(ey + ScaleByDpi(48, dpi), layout.statusBarRect.top - ScaleByDpi(6, dpi));
    layout.editorBoxRect = {eL, ey, eR, edBottom};

    const int inset       = ScaleByDpi(2, dpi);
    layout.editorCtrlRect = {layout.editorBoxRect.left + inset,
                             layout.editorBoxRect.top + inset,
                             std::max<int>(layout.editorBoxRect.left + inset + 20,
                                           layout.editorBoxRect.right - inset),
                             std::max<int>(layout.editorBoxRect.top + inset + 20,
                                           layout.editorBoxRect.bottom - inset)};
    return layout;
}

std::vector<NotesPageRowRects> NotesWorkspaceView::ComputePageRows(
    const RECT&                             listRect,
    const std::vector<notes::NotePageMeta>& pages,
    int                                     scrollOffset,
    int                                     dpi) {
    std::vector<NotesPageRowRects> rows;
    const int                      listH = listRect.bottom - listRect.top;
    if (pages.empty() || listH <= 0) {
        return rows;
    }

    const int rowH      = ScaleByDpi(kBasePageRowH, dpi);
    const int gapY      = ScaleByDpi(5, dpi);
    const int scrollW   = ScrollHelper::TrackHitWidthPx(dpi) + ScaleByDpi(2, dpi);
    const int padX      = ScaleByDpi(8, dpi);
    const int padY      = ScaleByDpi(5, dpi);
    const int delSize   = ScaleByDpi(18, dpi);
    const int timeW     = ScaleByDpi(54, dpi);
    const int totalH    = static_cast<int>(pages.size()) * (rowH + gapY) - gapY;
    const int maxScroll = std::max(0, totalH - listH);
    const int clamped   = std::clamp(scrollOffset, 0, maxScroll);

    int y = listRect.top - clamped;
    for (const auto& p : pages) {
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH + gapY;

        if (rowBottom <= listRect.top || rowTop >= listRect.bottom) {
            continue;
        }

        NotesPageRowRects r{};
        r.pageId  = p.id;
        r.rowRect = {listRect.left, rowTop, listRect.right - scrollW, rowBottom};

        const int innerL = r.rowRect.left + padX;
        const int innerR = r.rowRect.right - padX;
        const int line1B = rowTop + padY + ScaleByDpi(18, dpi);

        r.deleteBtn   = {r.rowRect.right - delSize - ScaleByDpi(4, dpi),
                         rowTop + ScaleByDpi(4, dpi),
                         r.rowRect.right - ScaleByDpi(4, dpi),
                         rowTop + ScaleByDpi(4, dpi) + delSize};
        r.timeRect    = {std::max<int>(innerL + 40, innerR - timeW), rowTop + padY, innerR, line1B};
        r.titleRect   = {innerL, rowTop + padY, std::max<int>(innerL + 30, r.timeRect.left - 4), line1B};
        r.previewRect = {innerL,
                         line1B + ScaleByDpi(2, dpi),
                         innerR,
                         std::max<int>(line1B + ScaleByDpi(14, dpi), rowBottom - padY)};
        rows.push_back(r);
    }
    return rows;
}

NotesHitResult NotesWorkspaceView::HitTest(int                                   x,
                                           int                                   y,
                                           const NotesLayout&                    layout,
                                           const std::vector<NotesPageRowRects>& pageRows,
                                           bool                                  hasActivePage,
                                           bool                                  canUndoDelete,
                                           bool                                  hasSearchQuery) noexcept {
    if (PointInRect(x, y, layout.toggleSidebarBtn)) {
        return {NotesAction::ToggleSidebar, 0};
    }
    if (PointInRect(x, y, layout.newPageBtn)) {
        return {NotesAction::NewPage, 0};
    }
    if (layout.sidebarVisible) {
        if (hasSearchQuery && PointInRect(x, y, layout.clearSearchBtn)) {
            return {NotesAction::ClearSearch, 0};
        }
        if (canUndoDelete && PointInRect(x, y, layout.undoDeleteBanner)) {
            return {NotesAction::UndoDelete, 0};
        }
        if (PointInRect(x, y, layout.pagesListRect)) {
            for (const auto& row : pageRows) {
                if (PointInRect(x, y, row.deleteBtn)) {
                    return {NotesAction::DeletePage, row.pageId};
                }
                if (PointInRect(x, y, row.rowRect)) {
                    return {NotesAction::SelectPage, row.pageId};
                }
            }
        }
    }

    if (hasActivePage) {
        if (PointInRect(x, y, layout.pinBtn)) {
            return {NotesAction::TogglePinPage, 0};
        }
        if (PointInRect(x, y, layout.wrapBtn)) {
            return {NotesAction::ToggleWordWrap, 0};
        }
        if (PointInRect(x, y, layout.saveBtn)) {
            return {NotesAction::SavePage, 0};
        }
        if (PointInRect(x, y, layout.deleteActiveBtn)) {
            return {NotesAction::DeletePage, 0};
        }
    }
    return {};
}

bool NotesWorkspaceView::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }
    DestroyFonts();
    titleFont_ = CreateUiFont(10, effectiveDpi, FW_SEMIBOLD);
    labelFont_ = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    smallFont_ = CreateUiFont(9, effectiveDpi, FW_NORMAL);
    tinyFont_  = CreateUiFont(8, effectiveDpi, FW_NORMAL);
    fontDpi_   = effectiveDpi;
    return titleFont_ != nullptr && labelFont_ != nullptr;
}

void NotesWorkspaceView::DestroyFonts() noexcept {
    auto del = [](HFONT& f) {
        if (f != nullptr) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    del(titleFont_);
    del(labelFont_);
    del(smallFont_);
    del(tinyFont_);
    fontDpi_        = 0;
    lastSearchFont_ = nullptr;
    lastTitleFont_  = nullptr;
}

void NotesWorkspaceView::EnsureInputBrush(COLORREF color) {
    if (inputBrush_ != nullptr && inputBrushColor_ == color) {
        return;
    }
    DestroyInputBrush();
    inputBrush_      = CreateSolidBrush(color);
    inputBrushColor_ = color;
}

void NotesWorkspaceView::DestroyInputBrush() noexcept {
    if (inputBrush_ != nullptr) {
        DeleteObject(inputBrush_);
        inputBrush_      = nullptr;
        inputBrushColor_ = CLR_INVALID;
    }
}

void NotesWorkspaceView::LoadPageContent(const notes::NotePage& page, bool focusTitle) {
    CancelAutoSaveTimer();
    ScopedSuppress guard(suppressTextEvents_);

    loadedPageId_ = page.meta.id;
    dirty_        = false;

    if (titleEditHwnd_ != nullptr && IsWindow(titleEditHwnd_)) {
        SetWindowTextW(titleEditHwnd_, page.meta.title.c_str());
    }
    editorCtrl_.SetText(page.body);
    RefreshLiveStats();

    if (visible_) {
        if (focusTitle && titleEditHwnd_ != nullptr && IsWindow(titleEditHwnd_)) {
            SetFocus(titleEditHwnd_);
            SendMessageW(titleEditHwnd_, EM_SETSEL, 0, -1);
        } else {
            editorCtrl_.Focus();
        }
    }
}

void NotesWorkspaceView::ClearEditorContent() {
    CancelAutoSaveTimer();
    ScopedSuppress guard(suppressTextEvents_);

    loadedPageId_    = 0;
    dirty_           = false;
    viewModel_.stats = {};
    if (titleEditHwnd_ != nullptr && IsWindow(titleEditHwnd_)) {
        SetWindowTextW(titleEditHwnd_, L"");
    }
    editorCtrl_.SetText(L"");
}

void NotesWorkspaceView::UpdateView(const NotesViewModel& viewModel,
                                    const RECT&           bounds,
                                    bool                  visible) {
    const auto prevHover  = viewModel_.hovered;
    const auto prevStats  = viewModel_.stats;

    if (!visible) {
        StopPagesScrollTimer();
        EndPagesScrollbarDrag();
    }

    viewModel_                        = viewModel;
    viewModel_.hovered                = visible ? prevHover : NotesHitResult{};
    viewModel_.pagesScroll            = pagesScroll_.offset;
    viewModel_.pagesScrollbarHovered  = pagesScroll_.hovered;
    viewModel_.pagesScrollbarDragging = pagesScroll_.dragging;
    viewModel_.dirty                  = dirty_;
    viewModel_.stats                  = (loadedPageId_ != 0) ? prevStats : notes::NoteTextStats{};
    bounds_                           = bounds;
    visible_                          = visible;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const NotesPalette pal = GetPaletteForTheme(viewModel_.systemTheme);
    editorCtrl_.ApplyFont(viewModel_.fontSizePt, dpi, viewModel_.monospace);
    editorCtrl_.ApplyTheme(viewModel_.systemTheme, pal.inputBg, pal.textPrimary);
    editorCtrl_.SetWordWrap(viewModel_.wordWrap);

    RecalculateLayout();
    SyncChildControls();
}

int NotesWorkspaceView::ComputePagesTotalHeight(int dpi) const noexcept {
    if (viewModel_.pages == nullptr || viewModel_.pages->empty()) {
        return 0;
    }
    const int rowH = ScaleByDpi(kBasePageRowH, dpi);
    const int gapY = ScaleByDpi(5, dpi);
    return static_cast<int>(viewModel_.pages->size()) * (rowH + gapY) - gapY;
}

void NotesWorkspaceView::RecalculateLayout() {
    const int  dpi            = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const bool hasActivePage  = (viewModel_.activePageId != 0);
    const bool hasSearchQuery = !viewModel_.searchQuery.empty();

    layout_ = ComputeLayout(bounds_,
                            dpi,
                            viewModel_.sidebarCollapsed,
                            hasActivePage,
                            viewModel_.canUndoDelete,
                            hasSearchQuery);
    if (viewModel_.pages != nullptr && layout_.sidebarVisible) {
        const int listH  = std::max<int>(1, layout_.pagesListRect.bottom - layout_.pagesListRect.top);
        const int totalH = ComputePagesTotalHeight(dpi);
        ScrollHelper::ClampState(pagesScroll_, listH, totalH);
        viewModel_.pagesScroll = pagesScroll_.offset;
        pageRows_ = ComputePageRows(
            layout_.pagesListRect, *viewModel_.pages, pagesScroll_.offset, dpi);
        pagesScrollbar_ = ScrollHelper::ComputeMetrics(
            layout_.pagesListRect,
            totalH,
            pagesScroll_.offset,
            dpi,
            pagesScroll_.hovered || pagesScroll_.dragging);
    } else {
        pageRows_.clear();
        pagesScrollbar_ = {};
    }
    viewModel_.pagesScrollbarHovered  = pagesScroll_.hovered;
    viewModel_.pagesScrollbarDragging = pagesScroll_.dragging;
}

void NotesWorkspaceView::SyncChildControls() {
    const bool showSearch = visible_ && layout_.sidebarVisible;
    const bool showEditor = visible_ && (viewModel_.activePageId != 0);

    if (searchEditHwnd_ != nullptr && IsWindow(searchEditHwnd_)) {
        if (!showSearch) {
            if (searchVisible_) {
                ShowWindow(searchEditHwnd_, SW_HIDE);
                searchVisible_ = false;
            }
        } else {
            if (smallFont_ != nullptr && lastSearchFont_ != smallFont_) {
                SendMessageW(
                    searchEditHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
                lastSearchFont_ = smallFont_;
            }
            if (!RectsEqual(lastSearchRect_, layout_.searchEditRect)) {
                SetWindowPos(searchEditHwnd_,
                             nullptr,
                             layout_.searchEditRect.left,
                             layout_.searchEditRect.top,
                             std::max<int>(20, layout_.searchEditRect.right - layout_.searchEditRect.left),
                             std::max<int>(16, layout_.searchEditRect.bottom - layout_.searchEditRect.top),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                lastSearchRect_ = layout_.searchEditRect;
            }
            if (!searchVisible_) {
                ShowWindow(searchEditHwnd_, SW_SHOW);
                searchVisible_ = true;
            }
        }
    }

    if (titleEditHwnd_ != nullptr && IsWindow(titleEditHwnd_)) {
        if (!showEditor) {
            if (titleVisible_) {
                ShowWindow(titleEditHwnd_, SW_HIDE);
                titleVisible_ = false;
            }
        } else {
            if (titleFont_ != nullptr && lastTitleFont_ != titleFont_) {
                SendMessageW(
                    titleEditHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(titleFont_), TRUE);
                lastTitleFont_ = titleFont_;
            }
            if (!RectsEqual(lastTitleRect_, layout_.titleEditRect)) {
                SetWindowPos(titleEditHwnd_,
                             nullptr,
                             layout_.titleEditRect.left,
                             layout_.titleEditRect.top,
                             std::max<int>(20, layout_.titleEditRect.right - layout_.titleEditRect.left),
                             std::max<int>(18, layout_.titleEditRect.bottom - layout_.titleEditRect.top),
                             SWP_NOZORDER | SWP_NOACTIVATE);
                lastTitleRect_ = layout_.titleEditRect;
            }
            if (!titleVisible_) {
                ShowWindow(titleEditHwnd_, SW_SHOW);
                titleVisible_ = true;
            }
        }
    }

    if (showEditor) {
        editorCtrl_.SetBounds(layout_.editorCtrlRect);
    }
    editorCtrl_.SetVisible(showEditor);
}

bool NotesWorkspaceView::FlushIfDirty() {
    CancelAutoSaveTimer();
    if (!dirty_ || loadedPageId_ == 0) {
        return false;
    }

    const std::wstring title = ReadTitleText();
    const std::wstring body  = editorCtrl_.GetText();
    dirty_                   = false;
    viewModel_.dirty         = false;

    if (onSavePage_) {
        onSavePage_(loadedPageId_, title, body);
    }
    RefreshLiveStats();
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
    return true;
}

bool NotesWorkspaceView::IsDirty() const noexcept {
    return dirty_;
}

uint64_t NotesWorkspaceView::LoadedPageId() const noexcept {
    return loadedPageId_;
}

int NotesWorkspaceView::PagesScroll() const noexcept {
    return pagesScroll_.offset;
}

bool NotesWorkspaceView::PagesScrollbarHovered() const noexcept {
    return pagesScroll_.hovered;
}

bool NotesWorkspaceView::PagesScrollbarDragging() const noexcept {
    return pagesScroll_.dragging;
}

const notes::NoteTextStats& NotesWorkspaceView::LiveStats() const noexcept {
    return viewModel_.stats;
}

const NotesHitResult& NotesWorkspaceView::Hovered() const noexcept {
    return viewModel_.hovered;
}

void NotesWorkspaceView::MarkDirtyAndScheduleAutoSave() {
    if (loadedPageId_ == 0) {
        return;
    }
    dirty_           = true;
    viewModel_.dirty = true;
    RefreshLiveStats();

    if (viewModel_.autoSave && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        SetTimer(hostHwnd_, kTimerAutoSave, constants::kNotesAutoSaveDelayMs, nullptr);
        autoSaveTimerActive_ = true;
    }
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

void NotesWorkspaceView::CancelAutoSaveTimer() noexcept {
    if (autoSaveTimerActive_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        KillTimer(hostHwnd_, kTimerAutoSave);
    }
    autoSaveTimerActive_ = false;
}

void NotesWorkspaceView::StartPagesScrollTimer() {
    if (!pagesScrollTimerActive_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        if (SetTimer(hostHwnd_, kTimerPagesScroll, ScrollHelper::kSmoothScrollIntervalMs, nullptr) != 0) {
            pagesScrollTimerActive_ = true;
        }
    }
}

void NotesWorkspaceView::StopPagesScrollTimer() noexcept {
    if (pagesScrollTimerActive_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        KillTimer(hostHwnd_, kTimerPagesScroll);
    }
    pagesScrollTimerActive_ = false;
}

void NotesWorkspaceView::EndPagesScrollbarDrag() noexcept {
    if (!pagesScroll_.dragging) {
        return;
    }
    ScrollHelper::EndDrag(pagesScroll_);
    viewModel_.pagesScrollbarDragging = false;
    if (hostHwnd_ != nullptr && GetCapture() == hostHwnd_) {
        ReleaseCapture();
    }
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        RecalculateLayout();
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

void NotesWorkspaceView::RefreshLiveStats() {
    viewModel_.stats = editorCtrl_.QueryTextStats();
}

void NotesWorkspaceView::OnShortcut(EditorShortcut shortcut) {
    switch (shortcut) {
        case EditorShortcut::Save:
            if (!FlushIfDirty() && onAction_) {
                onAction_(NotesAction::SavePage, loadedPageId_);
            }
            break;
        case EditorShortcut::NewPage:
            if (onAction_) {
                onAction_(NotesAction::NewPage, 0);
            }
            break;
        case EditorShortcut::FocusSearch:
            FocusSearch();
            break;
        case EditorShortcut::ToggleSidebar:
            if (onAction_) {
                onAction_(NotesAction::ToggleSidebar, 0);
            }
            break;
        default:
            break;
    }
}

std::wstring NotesWorkspaceView::ReadTitleText() const {
    if (titleEditHwnd_ == nullptr || !IsWindow(titleEditHwnd_)) {
        return {};
    }
    const int len = GetWindowTextLengthW(titleEditHwnd_);
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    GetWindowTextW(titleEditHwnd_, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

std::wstring NotesWorkspaceView::ReadSearchText() const {
    if (searchEditHwnd_ == nullptr || !IsWindow(searchEditHwnd_)) {
        return {};
    }
    const int len = GetWindowTextLengthW(searchEditHwnd_);
    if (len <= 0) {
        return {};
    }
    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    GetWindowTextW(searchEditHwnd_, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

bool NotesWorkspaceView::HandleCommand(WPARAM wParam, LPARAM /*lParam*/) {
    const UINT ctrlId = LOWORD(wParam);
    const UINT code   = HIWORD(wParam);

    if (ctrlId == kCtrlIdSearch && code == EN_CHANGE) {
        if (suppressTextEvents_ == 0 && onSearchChanged_) {
            onSearchChanged_(ReadSearchText());
        }
        return true;
    }
    if (ctrlId == kCtrlIdTitle && code == EN_CHANGE) {
        if (suppressTextEvents_ == 0) {
            MarkDirtyAndScheduleAutoSave();
        }
        return true;
    }
    if (ctrlId == kCtrlIdBody && code == EN_CHANGE) {
        if (suppressTextEvents_ == 0 && !editorCtrl_.IsSuppressingNotifications()) {
            MarkDirtyAndScheduleAutoSave();
        }
        return true;
    }
    return false;
}

bool NotesWorkspaceView::HandleNotify(LPARAM lParam) {
    const auto* nmh = reinterpret_cast<const NMHDR*>(lParam);
    if (nmh == nullptr || nmh->idFrom != kCtrlIdBody) {
        return false;
    }
    if (nmh->code == EN_SELCHANGE) {
        if (loadedPageId_ != 0 && suppressTextEvents_ == 0 &&
            !editorCtrl_.IsSuppressingNotifications()) {
            RefreshLiveStats();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, &layout_.statusBarRect, FALSE);
            }
        }
        return true;
    }
    return false;
}

bool NotesWorkspaceView::HandleTimer(WPARAM timerId) {
    if (timerId == kTimerAutoSave) {
        FlushIfDirty();
        return true;
    }
    if (timerId == kTimerPagesScroll) {
        const int  dpi       = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
        const int  listH     = std::max<int>(1, layout_.pagesListRect.bottom - layout_.pagesListRect.top);
        const int  totalH    = ComputePagesTotalHeight(dpi);
        bool       changed   = false;
        const bool keepGoing = ScrollHelper::StepAnimation(pagesScroll_, listH, totalH, &changed);
        if (!keepGoing) {
            StopPagesScrollTimer();
        }
        if (changed) {
            viewModel_.pagesScroll = pagesScroll_.offset;
            RecalculateLayout();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, nullptr, FALSE);
                UpdateWindow(hostHwnd_);
            }
        }
        return true;
    }
    return false;
}

bool NotesWorkspaceView::HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush) {
    if (editHwnd == nullptr) {
        return false;
    }
    if (editHwnd == searchEditHwnd_ || editHwnd == titleEditHwnd_) {
        const NotesPalette pal = GetPaletteForTheme(viewModel_.systemTheme);
        EnsureInputBrush(pal.inputBg);
        SetTextColor(dc, pal.textPrimary);
        SetBkColor(dc, pal.inputBg);
        outBrush = inputBrush_;
        return true;
    }
    if (editHwnd == editorCtrl_.GetHwnd() && !editorCtrl_.IsRichEdit()) {
        SetTextColor(dc, editorCtrl_.GetTextColor());
        SetBkColor(dc, editorCtrl_.GetBackgroundColor());
        outBrush = editorCtrl_.GetBackgroundBrush();
        return true;
    }
    return false;
}

bool NotesWorkspaceView::HandleLButtonDown(int x, int y) {
    if (!visible_ || !layout_.sidebarVisible) {
        return false;
    }
    if (ScrollHelper::BeginDrag(pagesScroll_, x, y, pagesScrollbar_)) {
        StopPagesScrollTimer();
        viewModel_.pagesScroll            = pagesScroll_.offset;
        viewModel_.pagesScrollbarHovered  = true;
        viewModel_.pagesScrollbarDragging = true;
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            SetCapture(hostHwnd_);
            RecalculateLayout();
            InvalidateRect(hostHwnd_, nullptr, FALSE);
            UpdateWindow(hostHwnd_);
        }
        return true;
    }
    return false;
}

bool NotesWorkspaceView::HandleMouseMove(int x, int y, WPARAM wParam) {
    if (!visible_) {
        return false;
    }
    if (pagesScroll_.dragging) {
        if (wParam != 0 && (wParam & MK_LBUTTON) == 0) {
            EndPagesScrollbarDrag();
        } else if (ScrollHelper::UpdateDrag(pagesScroll_, y, pagesScrollbar_)) {
            viewModel_.pagesScroll = pagesScroll_.offset;
            RecalculateLayout();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, nullptr, FALSE);
                UpdateWindow(hostHwnd_);
            }
        }
        return true;
    }

    const bool nextSbHover =
        layout_.sidebarVisible && (ScrollHelper::HitTest(x, y, pagesScrollbar_) != ScrollbarHit::None);
    const NotesHitResult next =
        nextSbHover
            ? NotesHitResult{}
            : HitTest(x,
                      y,
                      layout_,
                      pageRows_,
                      viewModel_.activePageId != 0,
                      viewModel_.canUndoDelete,
                      !viewModel_.searchQuery.empty());
    if (next.action != viewModel_.hovered.action || next.pageId != viewModel_.hovered.pageId ||
        nextSbHover != pagesScroll_.hovered) {
        viewModel_.hovered               = next;
        pagesScroll_.hovered             = nextSbHover;
        viewModel_.pagesScrollbarHovered = nextSbHover;
        RecalculateLayout();
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

void NotesWorkspaceView::HandleMouseLeave() {
    if (pagesScroll_.dragging) {
        return;
    }
    if (viewModel_.hovered.action != NotesAction::None || viewModel_.hovered.pageId != 0 ||
        pagesScroll_.hovered) {
        viewModel_.hovered               = {};
        pagesScroll_.hovered             = false;
        viewModel_.pagesScrollbarHovered = false;
        RecalculateLayout();
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
        }
    }
}

void NotesWorkspaceView::HandleCaptureLost() {
    EndPagesScrollbarDrag();
}

bool NotesWorkspaceView::HandleMouseWheel(int x, int y, int rawWheelDelta) {
    if (!visible_ || !layout_.sidebarVisible || !PointInRect(x, y, layout_.pagesListRect)) {
        return false;
    }
    if (pagesScroll_.dragging || viewModel_.pages == nullptr || viewModel_.pages->empty()) {
        return true;
    }
    const int dpi    = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const int listH  = std::max<int>(1, layout_.pagesListRect.bottom - layout_.pagesListRect.top);
    const int totalH = ComputePagesTotalHeight(dpi);
    const ScrollWheelResult res =
        ScrollHelper::ApplyWheelDelta(pagesScroll_, rawWheelDelta, listH, totalH, dpi);

    if (res.needAnimation) {
        StartPagesScrollTimer();
    } else if (std::abs(rawWheelDelta) < WHEEL_DELTA) {
        StopPagesScrollTimer();
    }

    if (res.changed) {
        viewModel_.pagesScroll = pagesScroll_.offset;
        RecalculateLayout();
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
            UpdateWindow(hostHwnd_);
        }
    }
    return true;
}

bool NotesWorkspaceView::HandleLButtonUp(int x, int y) {
    if (!visible_) {
        return false;
    }
    if (pagesScroll_.dragging) {
        EndPagesScrollbarDrag();
        HandleMouseMove(x, y, 0);
        return true;
    }
    const NotesHitResult hit = HitTest(x,
                                       y,
                                       layout_,
                                       pageRows_,
                                       viewModel_.activePageId != 0,
                                       viewModel_.canUndoDelete,
                                       !viewModel_.searchQuery.empty());
    if (hit.action == NotesAction::None) {
        return false;
    }
    if (hit.action == NotesAction::SavePage) {
        if (!FlushIfDirty() && onAction_) {
            onAction_(NotesAction::SavePage, loadedPageId_);
        }
        return true;
    }
    if (hit.action == NotesAction::ClearSearch) {
        ClearSearchInput();
        return true;
    }
    if (onAction_) {
        onAction_(hit.action, hit.pageId);
    }
    return true;
}

void NotesWorkspaceView::FocusSearch() {
    if (!visible_) {
        return;
    }
    if (!layout_.sidebarVisible && onAction_) {
        onAction_(NotesAction::ToggleSidebar, 0);
    }
    if (searchEditHwnd_ != nullptr && IsWindow(searchEditHwnd_) && searchVisible_) {
        SetFocus(searchEditHwnd_);
        SendMessageW(searchEditHwnd_, EM_SETSEL, 0, -1);
    }
}

void NotesWorkspaceView::FocusBody() {
    if (visible_ && viewModel_.activePageId != 0) {
        editorCtrl_.Focus();
    }
}

void NotesWorkspaceView::ClearSearchInput() {
    if (searchEditHwnd_ != nullptr && IsWindow(searchEditHwnd_)) {
        ScopedSuppress guard(suppressTextEvents_);
        SetWindowTextW(searchEditHwnd_, L"");
    }
    if (onSearchChanged_) {
        onSearchChanged_(L"");
    }
}

bool NotesWorkspaceView::PaintToDc(HDC                   targetDc,
                                   const RECT&           bounds,
                                   const NotesViewModel& viewModel) {
    if (targetDc == nullptr || bounds.right <= bounds.left || bounds.bottom <= bounds.top) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const NotesPalette pal           = GetPaletteForTheme(viewModel.systemTheme);
    const bool         hasActivePage = (viewModel.activePageId != 0);
    const bool         hasQuery      = !viewModel.searchQuery.empty();
    const NotesLayout  layout        = ComputeLayout(
        bounds, dpi, viewModel.sidebarCollapsed, hasActivePage, viewModel.canUndoDelete, hasQuery);

    const int btnRadius  = ScaleByDpi(6, dpi);
    const int cardRadius = ScaleByDpi(8, dpi);
    HGDIOBJ   oldFont    = SelectObject(targetDc, labelFont_);
    SetBkMode(targetDc, TRANSPARENT);

    auto drawBtn = [&](const RECT&    r,
                       const wchar_t* text,
                       NotesAction    act,
                       bool           active    = false,
                       bool           saveStyle = false,
                       bool           danger    = false,
                       COLORREF       fgOverride = CLR_INVALID) {
        if (r.right <= r.left || r.bottom <= r.top) {
            return;
        }
        const bool hovered = (viewModel.hovered.action == act);
        COLORREF   fill    = pal.buttonBg;
        COLORREF   fg      = (fgOverride != CLR_INVALID) ? fgOverride : pal.textPrimary;
        if (saveStyle) {
            fill = hovered ? pal.saveHover : pal.saveBg;
            fg   = RGB(255, 255, 255);
        } else if (danger && hovered) {
            fill = pal.dangerHover;
            fg   = RGB(255, 255, 255);
        } else if (active) {
            fill = pal.buttonActive;
            fg   = pal.activeText;
        } else if (hovered) {
            fill = pal.buttonHover;
        }

        DrawRoundedBox(targetDc, r, btnRadius, fill, active ? pal.buttonActive : pal.cardBorder);
        SelectObject(targetDc, labelFont_);
        SetTextColor(targetDc, fg);
        RECT tr = r;
        DrawTextW(targetDc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    };

    // 1. Left Pages Sidebar Pane
    if (layout.sidebarVisible) {
        DrawRoundedBox(targetDc, layout.pagesPaneRect, cardRadius, pal.paneBg, pal.cardBorder);

        drawBtn(layout.newPageBtn, L"+ New Page", NotesAction::NewPage, true);

        // Search input container + optional clear (×) button
        DrawRoundedBox(targetDc, layout.searchBoxRect, btnRadius, pal.inputBg, pal.cardBorder);
        if (!hasQuery) {
            SelectObject(targetDc, tinyFont_);
            SetTextColor(targetDc, pal.textSecondary);
            RECT phRc = layout.searchEditRect;
            DrawTextW(targetDc,
                      L"Search pages...",
                      -1,
                      &phRc,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        } else {
            drawBtn(layout.clearSearchBtn, L"\x00D7", NotesAction::ClearSearch);
        }

        // Clipped scrollable page cards list
        const int savedDc = SaveDC(targetDc);
        IntersectClipRect(targetDc,
                          layout.pagesListRect.left,
                          layout.pagesListRect.top,
                          layout.pagesListRect.right,
                          layout.pagesListRect.bottom);

        if (viewModel.pages == nullptr || viewModel.pages->empty()) {
            SelectObject(targetDc, smallFont_);
            SetTextColor(targetDc, pal.textSecondary);
            RECT emptyRc = layout.pagesListRect;
            emptyRc.top += ScaleByDpi(20, dpi);
            DrawTextW(targetDc,
                      hasQuery ? L"No matching pages." : L"No pages yet.\nClick + New Page.",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_WORDBREAK);
        } else {
            const auto rows = ComputePageRows(
                layout.pagesListRect, *viewModel.pages, viewModel.pagesScroll, dpi);
            for (const auto& row : rows) {
                const notes::NotePageMeta* meta = nullptr;
                for (const auto& p : *viewModel.pages) {
                    if (p.id == row.pageId) {
                        meta = &p;
                        break;
                    }
                }
                if (meta == nullptr) {
                    continue;
                }

                const bool isSelected = (meta->id == viewModel.activePageId);
                const bool isHovered =
                    ((viewModel.hovered.action == NotesAction::SelectPage ||
                      viewModel.hovered.action == NotesAction::DeletePage) &&
                     viewModel.hovered.pageId == meta->id);

                COLORREF bg     = isSelected ? pal.buttonHover : (isHovered ? pal.cardBg : pal.paneBg);
                COLORREF border = isSelected ? pal.accent : (isHovered ? pal.cardBorder : pal.paneBg);
                DrawRoundedBox(targetDc, row.rowRect, btnRadius, bg, border);

                // Page title (with ★ prefix when pinned)
                SelectObject(targetDc, labelFont_);
                SetTextColor(targetDc, pal.textPrimary);
                std::wstring dispTitle = meta->pinned ? (L"\x2605 " + meta->title) : meta->title;
                RECT         tRc       = row.titleRect;
                DrawTextW(targetDc,
                          dispTitle.c_str(),
                          -1,
                          &tRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

                // Hover delete button OR short timestamp
                if (isHovered) {
                    const bool delHover =
                        (viewModel.hovered.action == NotesAction::DeletePage &&
                         viewModel.hovered.pageId == meta->id);
                    DrawRoundedBox(targetDc,
                                   row.deleteBtn,
                                   ScaleByDpi(4, dpi),
                                   delHover ? pal.dangerHover : pal.buttonBg,
                                   delHover ? pal.dangerHover : pal.cardBorder);
                    SelectObject(targetDc, labelFont_);
                    SetTextColor(targetDc, delHover ? RGB(255, 255, 255) : pal.textSecondary);
                    RECT delRc = row.deleteBtn;
                    DrawTextW(targetDc, L"\x00D7", -1, &delRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                } else {
                    SelectObject(targetDc, tinyFont_);
                    SetTextColor(targetDc, pal.textSecondary);
                    const std::wstring ts = notes::NotesStore::FormatTimestampLabel(meta->updatedUtc);
                    RECT               tsRc = row.timeRect;
                    DrawTextW(targetDc,
                              ts.c_str(),
                              -1,
                              &tsRc,
                              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                }

                // 1-line body preview snippet
                SelectObject(targetDc, tinyFont_);
                SetTextColor(targetDc, pal.textSecondary);
                const std::wstring snippet =
                    meta->preview.empty() ? L"Empty page" : meta->preview;
                RECT pRc = row.previewRect;
                DrawTextW(targetDc,
                          snippet.c_str(),
                          -1,
                          &pRc,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            }

            // Interactive Windows 11 Fluent expanding scrollbar when pages overflow listRect
            const int rowH   = ScaleByDpi(kBasePageRowH, dpi);
            const int gapY   = ScaleByDpi(5, dpi);
            const int totalH = static_cast<int>(viewModel.pages->size()) * (rowH + gapY) - gapY;
            const bool sbExpanded = viewModel.pagesScrollbarHovered || viewModel.pagesScrollbarDragging;
            const ScrollbarMetrics sbMetrics = ScrollHelper::ComputeMetrics(
                layout.pagesListRect, totalH, viewModel.pagesScroll, dpi, sbExpanded);
            ScrollHelper::PaintScrollbar(targetDc,
                                         sbMetrics,
                                         pal.cardBg,
                                         pal.textSecondary,
                                         pal.accent,
                                         sbExpanded,
                                         viewModel.pagesScrollbarDragging);
        }
        RestoreDC(targetDc, savedDc);

        // Soft-trash Undo Delete banner
        if (viewModel.canUndoDelete) {
            const bool hovered = (viewModel.hovered.action == NotesAction::UndoDelete);
            DrawRoundedBox(targetDc,
                           layout.undoDeleteBanner,
                           btnRadius,
                           hovered ? pal.buttonHover : pal.cardBg,
                           pal.accent);
            SelectObject(targetDc, tinyFont_);
            SetTextColor(targetDc, pal.accent);
            RECT uRc = layout.undoDeleteBanner;
            DrawTextW(targetDc,
                      L"Page deleted \x2014 Undo",
                      -1,
                      &uRc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }

    // 2. Right Notepad Editor Toolbar & Canvas
    drawBtn(layout.toggleSidebarBtn,
            L"\x2630",
            NotesAction::ToggleSidebar,
            !layout.sidebarVisible);

    if (hasActivePage) {
        // Title box frame
        DrawRoundedBox(targetDc, layout.titleBoxRect, btnRadius, pal.inputBg, pal.cardBorder);

        drawBtn(layout.pinBtn,
                viewModel.activePagePinned ? L"\x2605" : L"\x2606",
                NotesAction::TogglePinPage,
                false,
                false,
                false,
                viewModel.activePagePinned ? pal.pinColor : pal.textSecondary);
        drawBtn(layout.wrapBtn,
                viewModel.wordWrap ? L"Wrap" : L"Raw",
                NotesAction::ToggleWordWrap,
                viewModel.wordWrap);
        drawBtn(layout.saveBtn,
                L"Save",
                NotesAction::SavePage,
                false,
                viewModel.dirty);
        drawBtn(layout.deleteActiveBtn,
                L"\x00D7",
                NotesAction::DeletePage,
                false,
                false,
                true);

        // Editor body border frame
        DrawRoundedBox(targetDc,
                       layout.editorBoxRect,
                       cardRadius,
                       pal.inputBg,
                       viewModel.dirty ? pal.accent : pal.cardBorder);
    } else {
        if (!layout.sidebarVisible) {
            drawBtn(layout.newPageBtn, L"+ New Page", NotesAction::NewPage, true);
        }
        DrawRoundedBox(targetDc, layout.editorBoxRect, cardRadius, pal.cardBg, pal.cardBorder);
        SelectObject(targetDc, smallFont_);
        SetTextColor(targetDc, pal.textSecondary);
        RECT emptyEd = layout.editorBoxRect;
        emptyEd.top += ScaleByDpi(48, dpi);
        DrawTextW(targetDc,
                  L"Select a saved page or click + New Page (Ctrl+N)\nto start writing in Notepad.",
                  -1,
                  &emptyEd,
                  DT_CENTER | DT_WORDBREAK);
    }

    // 3. Bottom Status Bar (Save state + Line/Col/Words/Chars)
    SelectObject(targetDc, tinyFont_);
    if (hasActivePage) {
        std::wstring saveStatus;
        if (viewModel.dirty) {
            SetTextColor(targetDc, pal.unsavedColor);
            saveStatus = viewModel.autoSave ? L"\x25CF Unsaved (auto-saving...)"
                                            : L"\x25CF Unsaved changes (Ctrl+S)";
        } else {
            SetTextColor(targetDc, pal.textSecondary);
            const std::wstring ts = notes::NotesStore::FormatTimestampLabel(viewModel.activeUpdatedUtc);
            saveStatus = ts.empty() ? L"Saved" : (L"Saved \x00B7 " + ts);
        }
        RECT leftStatus = layout.statusBarRect;
        DrawTextW(targetDc,
                  saveStatus.c_str(),
                  -1,
                  &leftStatus,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SetTextColor(targetDc, pal.textSecondary);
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
    } else {
        SetTextColor(targetDc, pal.textSecondary);
        RECT sRc = layout.statusBarRect;
        DrawTextW(targetDc,
                  L"Ctrl+N New Page  \x00B7  Ctrl+S Save  \x00B7  Ctrl+F Search",
                  -1,
                  &sRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    SelectObject(targetDc, oldFont);
    return true;
}

LRESULT CALLBACK NotesWorkspaceView::TitleSubclassProc(HWND   hwnd,
                                                       UINT   msg,
                                                       WPARAM wParam,
                                                       LPARAM lParam) {
    auto* self = reinterpret_cast<NotesWorkspaceView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) {
        const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_RETURN) {
                self->FocusBody();
                return 0;
            }
            if (ctrlDown && wParam == 'S') {
                self->OnShortcut(EditorShortcut::Save);
                return 0;
            }
            if (ctrlDown && wParam == 'N') {
                self->OnShortcut(EditorShortcut::NewPage);
                return 0;
            }
            if (ctrlDown && wParam == 'F') {
                self->OnShortcut(EditorShortcut::FocusSearch);
                return 0;
            }
        } else if (msg == WM_CHAR &&
                   (wParam == VK_RETURN || wParam == 0x13 || wParam == 0x0E || wParam == 0x06)) {
            return 0;
        }
        if (msg == WM_PAINT && GetWindowTextLengthW(hwnd) == 0 && GetFocus() != hwnd) {
            const LRESULT res = (self->origTitleProc_ != nullptr)
                                    ? CallWindowProcW(self->origTitleProc_, hwnd, msg, wParam, lParam)
                                    : DefWindowProcW(hwnd, msg, wParam, lParam);
            HDC dc = GetDC(hwnd);
            if (dc != nullptr) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const NotesPalette pal = GetPaletteForTheme(self->viewModel_.systemTheme);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, pal.textSecondary);
                HGDIOBJ oldF = (self->titleFont_ != nullptr) ? SelectObject(dc, self->titleFont_) : nullptr;
                DrawTextW(dc, L"Page title...", -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                if (oldF != nullptr) SelectObject(dc, oldF);
                ReleaseDC(hwnd, dc);
            }
            return res;
        }
        if (self->origTitleProc_ != nullptr) {
            return CallWindowProcW(self->origTitleProc_, hwnd, msg, wParam, lParam);
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK NotesWorkspaceView::SearchSubclassProc(HWND   hwnd,
                                                        UINT   msg,
                                                        WPARAM wParam,
                                                        LPARAM lParam) {
    auto* self = reinterpret_cast<NotesWorkspaceView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) {
        const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (msg == WM_KEYDOWN) {
            if (wParam == VK_ESCAPE) {
                self->ClearSearchInput();
                return 0;
            }
            if (wParam == VK_RETURN && self->viewModel_.pages != nullptr &&
                !self->viewModel_.pages->empty()) {
                if (self->onAction_) {
                    self->onAction_(NotesAction::SelectPage, self->viewModel_.pages->front().id);
                }
                return 0;
            }
            if (ctrlDown && wParam == 'N') {
                self->OnShortcut(EditorShortcut::NewPage);
                return 0;
            }
        } else if (msg == WM_CHAR && (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == 0x0E)) {
            return 0;
        }
        if (msg == WM_PAINT && GetWindowTextLengthW(hwnd) == 0 && GetFocus() != hwnd) {
            const LRESULT res = (self->origSearchProc_ != nullptr)
                                    ? CallWindowProcW(self->origSearchProc_, hwnd, msg, wParam, lParam)
                                    : DefWindowProcW(hwnd, msg, wParam, lParam);
            HDC dc = GetDC(hwnd);
            if (dc != nullptr) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                const NotesPalette pal = GetPaletteForTheme(self->viewModel_.systemTheme);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, pal.textSecondary);
                HGDIOBJ oldF = (self->smallFont_ != nullptr) ? SelectObject(dc, self->smallFont_) : nullptr;
                DrawTextW(dc, L"Search pages...", -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                if (oldF != nullptr) SelectObject(dc, oldF);
                ReleaseDC(hwnd, dc);
            }
            return res;
        }
        if (self->origSearchProc_ != nullptr) {
            return CallWindowProcW(self->origSearchProc_, hwnd, msg, wParam, lParam);
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace tasknotes::ui
