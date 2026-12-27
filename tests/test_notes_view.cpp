#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/NotesEditorControl.h"
#include "tasknotes/ui/NotesWorkspaceView.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gNotesViewFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gNotesViewFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct DibSurface {
    HDC       dc     = nullptr;
    HBITMAP   bmp    = nullptr;
    HGDIOBJ   oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    int       width  = 0;
    int       height = 0;

    DibSurface(int w, int h) : width(w), height(h) {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits                  = nullptr;
        bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp != nullptr) {
            pixels = static_cast<uint32_t*>(bits);
            oldBmp = SelectObject(dc, bmp);
        }
    }

    ~DibSurface() {
        if (dc != nullptr) {
            if (oldBmp != nullptr) SelectObject(dc, oldBmp);
            if (bmp != nullptr) DeleteObject(bmp);
            DeleteDC(dc);
        }
    }
};

} // namespace

int RunNotesViewTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::notes;
    using namespace tasknotes::model;
    gNotesViewFailures = 0;

    // 1. Standard wide layout invariants (pages sidebar visible)
    const RECT wideBounds{0, 0, 580, 500};
    const auto wideLayout =
        NotesWorkspaceView::ComputeLayout(wideBounds, 96, false, true, true, true);
    ExpectTrue(wideLayout.sidebarVisible, "NotesView_SidebarVisibleAtWideWidth");
    ExpectTrue(wideLayout.pagesPaneRect.right < wideLayout.editorPaneRect.left,
               "NotesView_PagesAndEditorNonOverlapping");
    ExpectTrue(wideLayout.titleBoxRect.left > wideLayout.toggleSidebarBtn.right &&
                   wideLayout.titleBoxRect.right < wideLayout.pinBtn.left &&
                   wideLayout.saveBtn.right < wideLayout.deleteActiveBtn.left,
               "NotesView_ToolbarControlsOrderedWithoutOverlap");
    ExpectTrue(wideLayout.editorBoxRect.bottom < wideLayout.statusBarRect.top,
               "NotesView_EditorAboveStatusBar");
    ExpectTrue(wideLayout.undoDeleteBanner.top > wideLayout.pagesListRect.bottom,
               "NotesView_UndoBannerBelowPagesList");
    ExpectTrue(wideLayout.clearSearchBtn.right > wideLayout.clearSearchBtn.left,
               "NotesView_ClearSearchBtnPresentWhenQueryActive");

    // 2. Auto-collapse sidebar on narrow width & manual collapse
    const RECT narrowBounds{0, 0, 340, 400};
    const auto narrowLayout =
        NotesWorkspaceView::ComputeLayout(narrowBounds, 96, false, true, false, false);
    ExpectTrue(!narrowLayout.sidebarVisible, "NotesView_AutoCollapsesOnNarrowWidth");
    ExpectTrue(narrowLayout.editorPaneRect.left == narrowBounds.left,
               "NotesView_EditorExpandsFullWidthWhenCollapsed");

    const auto manualCollapsed =
        NotesWorkspaceView::ComputeLayout(wideBounds, 96, true, false, false, false);
    ExpectTrue(!manualCollapsed.sidebarVisible, "NotesView_ManualSidebarCollapse");
    ExpectTrue(manualCollapsed.newPageBtn.right > manualCollapsed.newPageBtn.left,
               "NotesView_CollapsedEmptyStateShowsNewPageBtn");

    // 3. Page rows & Hit-Testing
    std::vector<NotePageMeta> pages = {
        {101, L"Pinned Architecture", L"Modules & design", 1700000000, 1700000300, true, 128},
        {102, L"Daily Standup", L"Ship Notepad feature", 1700000100, 1700000200, false, 64},
    };
    const auto rows =
        NotesWorkspaceView::ComputePageRows(wideLayout.pagesListRect, pages, 0, 96);
    ExpectTrue(rows.size() == 2, "NotesView_ComputesPageRows");

    auto midX = [](const RECT& r) { return (r.left + r.right) / 2; };
    auto midY = [](const RECT& r) { return (r.top + r.bottom) / 2; };

    const auto hitSelect = NotesWorkspaceView::HitTest(
        midX(rows[1].titleRect), midY(rows[1].titleRect), wideLayout, rows, true, true, true);
    ExpectTrue(hitSelect.action == NotesAction::SelectPage && hitSelect.pageId == 102,
               "NotesView_HitTestSelectPage");

    const auto hitDelRow = NotesWorkspaceView::HitTest(
        midX(rows[0].deleteBtn), midY(rows[0].deleteBtn), wideLayout, rows, true, true, true);
    ExpectTrue(hitDelRow.action == NotesAction::DeletePage && hitDelRow.pageId == 101,
               "NotesView_HitTestDeletePageRow");

    const auto hitSave = NotesWorkspaceView::HitTest(
        midX(wideLayout.saveBtn), midY(wideLayout.saveBtn), wideLayout, rows, true, true, true);
    ExpectTrue(hitSave.action == NotesAction::SavePage, "NotesView_HitTestSaveButton");

    const auto hitPin = NotesWorkspaceView::HitTest(
        midX(wideLayout.pinBtn), midY(wideLayout.pinBtn), wideLayout, rows, true, true, true);
    ExpectTrue(hitPin.action == NotesAction::TogglePinPage, "NotesView_HitTestPinButton");

    const auto hitUndo = NotesWorkspaceView::HitTest(midX(wideLayout.undoDeleteBanner),
                                                     midY(wideLayout.undoDeleteBanner),
                                                     wideLayout,
                                                     rows,
                                                     true,
                                                     true,
                                                     true);
    ExpectTrue(hitUndo.action == NotesAction::UndoDelete, "NotesView_HitTestUndoBanner");

    // 4. Headless PaintToDc verification (Dark, Light, HiDPI, empty & active states)
    NotesWorkspaceView view;
    NotesViewModel     vm{};
    vm.pages            = &pages;
    vm.activePageId     = 101;
    vm.activePagePinned = true;
    vm.dirty            = true;
    vm.canUndoDelete    = true;
    vm.systemTheme      = SystemTheme::Dark;
    vm.dpiScale         = 96;
    vm.stats            = {3, 12, 24, 128};

    DibSurface darkSurf(580, 500);
    ExpectTrue(view.PaintToDc(darkSurf.dc, wideBounds, vm), "NotesView_PaintDarkActiveSucceeds");

    vm.systemTheme  = SystemTheme::Light;
    vm.dpiScale     = 144;
    vm.dirty        = false;
    vm.activePageId = 0;
    DibSurface lightSurf(870, 750);
    ExpectTrue(view.PaintToDc(lightSurf.dc, RECT{0, 0, 870, 750}, vm),
               "NotesView_PaintLightHiDpiEmptySucceeds");

    // 5. Live Win32 NotesEditorControl smoke test on hidden parent window
    HWND hiddenHost = CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 0, 0, 300, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ExpectTrue(hiddenHost != nullptr, "NotesEditor_CreateHiddenHost");
    if (hiddenHost != nullptr) {
        NotesEditorControl editor;
        ExpectTrue(editor.Initialize(hiddenHost, GetModuleHandleW(nullptr), 4100),
                   "NotesEditor_InitializeSucceeds");
        editor.ApplyFont(10, 96, true);
        editor.ApplyTheme(SystemTheme::Dark, RGB(38, 38, 42), RGB(246, 246, 248));
        editor.SetWordWrap(false);
        editor.SetWordWrap(true);
        editor.SetText(L"First line\nSecond line with star \x2605");
        ExpectTrue(editor.GetText() == L"First line\nSecond line with star \x2605",
                   "NotesEditor_SetGetTextRoundTrip");
        const auto stats = editor.QueryTextStats();
        ExpectTrue(stats.line == 1 && stats.column == 1 && stats.wordCount == 7,
                   "NotesEditor_QueryTextStatsMatches");
        SendMessageW(editor.GetHwnd(), EM_SETSEL, 14, 14);
        const auto statsLine2 = editor.QueryTextStats();
        ExpectTrue(statsLine2.line == 2 && statsLine2.column >= 3,
                   "NotesEditor_QueryTextStatsLine2Caret");
        editor.Shutdown();
        DestroyWindow(hiddenHost);
    }

    return gNotesViewFailures;
}
