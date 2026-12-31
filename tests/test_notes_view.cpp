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

    // 1. Unified sidebar + minimalist Text Page editor layout invariants
    const RECT sideBounds{12, 120, 200, 460};
    const RECT editorBounds{226, 14, 766, 526};
    const auto layout =
        NotesWorkspaceView::ComputeLayout(sideBounds, editorBounds, 96, true, true, true);

    ExpectTrue(layout.pagesVisible, "NotesView_UnifiedSidebarPagesVisible");
    ExpectTrue(layout.pagesPaneRect.right < layout.editorPaneRect.left,
               "NotesView_SidebarPagesAndEditorNonOverlapping");
    ExpectTrue(layout.titleBoxRect.left == editorBounds.left &&
                   layout.titleBoxRect.right < layout.pinBtn.left &&
                   layout.pinBtn.right == editorBounds.right,
               "NotesView_MinimalistHeaderHasOnlyTitleAndStar");
    ExpectTrue(layout.editorBoxRect.top > layout.titleBoxRect.bottom &&
                   layout.editorBoxRect.bottom < layout.statusBarRect.top,
               "NotesView_EditorBetweenHeaderAndStatusBar");
    ExpectTrue(layout.undoDeleteBanner.top > layout.pagesListRect.bottom,
               "NotesView_UndoBannerBelowPagesList");
    ExpectTrue(layout.clearSearchBtn.right > layout.clearSearchBtn.left,
               "NotesView_ClearSearchBtnPresentWhenQueryActive");

    // 2. Tiny sidebar region hides pages cleanly without breaking editor
    const RECT tinySide{12, 120, 200, 150};
    const auto tinyLayout =
        NotesWorkspaceView::ComputeLayout(tinySide, editorBounds, 96, true, false, false);
    ExpectTrue(!tinyLayout.pagesVisible && tinyLayout.titleBoxRect.right > tinyLayout.titleBoxRect.left,
               "NotesView_HidesPagesIfSidebarTooShort");

    // 3. Page rows & Hit-Testing across both unified sidebar and editor header
    std::vector<NotePageMeta> pages = {
        {101, L"Pinned Architecture", L"Modules & design", 1700000000, 1700000300, true, 128},
        {102, L"Daily Standup", L"Ship Notepad feature", 1700000100, 1700000200, false, 64},
    };
    const auto rows = NotesWorkspaceView::ComputePageRows(layout.pagesListRect, pages, 0, 96);
    ExpectTrue(rows.size() == 2, "NotesView_ComputesPageRows");

    auto midX = [](const RECT& r) { return (r.left + r.right) / 2; };
    auto midY = [](const RECT& r) { return (r.top + r.bottom) / 2; };

    const auto hitSelect = NotesWorkspaceView::HitTest(midX(rows[1].titleRect),
                                                       midY(rows[1].titleRect),
                                                       layout,
                                                       rows,
                                                       true,
                                                       false, // Even when viewing Tasks/Settings tab
                                                       true,
                                                       true,
                                                       true);
    ExpectTrue(hitSelect.action == NotesAction::SelectPage && hitSelect.pageId == 102,
               "NotesView_HitTestSelectPageAcrossTabs");

    const auto hitDelRow = NotesWorkspaceView::HitTest(midX(rows[0].deleteBtn),
                                                       midY(rows[0].deleteBtn),
                                                       layout,
                                                       rows,
                                                       true,
                                                       true,
                                                       true,
                                                       true,
                                                       true);
    ExpectTrue(hitDelRow.action == NotesAction::DeletePage && hitDelRow.pageId == 101,
               "NotesView_HitTestDeletePageRow");

    const auto hitPin = NotesWorkspaceView::HitTest(midX(layout.pinBtn),
                                                    midY(layout.pinBtn),
                                                    layout,
                                                    rows,
                                                    true,
                                                    true,
                                                    true,
                                                    true,
                                                    true);
    ExpectTrue(hitPin.action == NotesAction::TogglePinPage, "NotesView_HitTestStarButton");

    const auto hitPinHidden = NotesWorkspaceView::HitTest(midX(layout.pinBtn),
                                                          midY(layout.pinBtn),
                                                          layout,
                                                          rows,
                                                          true,
                                                          false, // Editor hidden on Tasks tab
                                                          true,
                                                          true,
                                                          true);
    ExpectTrue(hitPinHidden.action == NotesAction::None,
               "NotesView_StarButtonIgnoredWhenEditorHidden");

    const auto hitUndo = NotesWorkspaceView::HitTest(midX(layout.undoDeleteBanner),
                                                     midY(layout.undoDeleteBanner),
                                                     layout,
                                                     rows,
                                                     true,
                                                     true,
                                                     true,
                                                     true,
                                                     true);
    ExpectTrue(hitUndo.action == NotesAction::UndoDelete, "NotesView_HitTestUndoBanner");

    // 4. Headless PaintToDc verification (Dark full, Sidebar-only, Light HiDPI empty)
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

    DibSurface darkSurf(780, 540);
    ExpectTrue(view.PaintToDc(darkSurf.dc, sideBounds, editorBounds, true, true, vm),
               "NotesView_PaintDarkActiveSucceeds");

    ExpectTrue(view.PaintToDc(darkSurf.dc, sideBounds, editorBounds, true, false, vm),
               "NotesView_PaintSidebarOnlySucceeds");

    vm.systemTheme  = SystemTheme::Light;
    vm.dpiScale     = 144;
    vm.dirty        = false;
    vm.activePageId = 0;
    DibSurface lightSurf(1170, 810);
    ExpectTrue(view.PaintToDc(lightSurf.dc,
                              RECT{18, 180, 300, 690},
                              RECT{340, 21, 1149, 789},
                              true,
                              true,
                              vm),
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

        // 6. Live NotesWorkspaceView Primary Heading (H1) auto-title scraping test
        NotesWorkspaceView liveView;
        std::wstring       savedTitleArg;
        std::wstring       savedBodyArg;
        ExpectTrue(liveView.Initialize(
                       hiddenHost,
                       GetModuleHandleW(nullptr),
                       {},
                       [&](uint64_t, const std::wstring& title, const std::wstring& body) {
                           savedTitleArg = title;
                           savedBodyArg  = body;
                       },
                       {}),
                   "NotesView_LiveInitializeSucceeds");

        NotePage blankPage{};
        blankPage.meta.id    = 501;
        blankPage.meta.title = L"Untitled Page";
        blankPage.body       = L"";
        liveView.LoadPageContent(blankPage, false);
        ExpectTrue(!liveView.HasExplicitTitle() && liveView.CurrentTitleText().empty(),
                   "NotesView_BlankPageLeavesTitleEmptyForPlaceholder");

        // Typing a Primary Heading in body auto-scrapes title live while keeping hasExplicitTitle = false
        HWND bodyHwnd  = GetDlgItem(hiddenHost, NotesWorkspaceView::kCtrlIdBody);
        HWND titleHwnd = GetDlgItem(hiddenHost, NotesWorkspaceView::kCtrlIdTitle);
        ExpectTrue(bodyHwnd != nullptr && titleHwnd != nullptr,
                   "NotesView_LiveChildControlsAccessible");
        if (bodyHwnd != nullptr && titleHwnd != nullptr) {
            SetWindowTextW(bodyHwnd, L"# First Heading\r\nDetails");
            liveView.HandleCommand(MAKEWPARAM(NotesWorkspaceView::kCtrlIdBody, EN_CHANGE),
                                   reinterpret_cast<LPARAM>(bodyHwnd));
            ExpectTrue(!liveView.HasExplicitTitle() &&
                           liveView.CurrentTitleText() == L"First Heading",
                       "NotesView_AutoScrapesPrimaryHeadingLive");

            // Editing the H1 keeps syncing live until user sets an explicit title
            SetWindowTextW(bodyHwnd, L"# Updated **Heading**\r\nDetails");
            liveView.HandleCommand(MAKEWPARAM(NotesWorkspaceView::kCtrlIdBody, EN_CHANGE),
                                   reinterpret_cast<LPARAM>(bodyHwnd));
            ExpectTrue(liveView.CurrentTitleText() == L"Updated Heading",
                       "NotesView_UpdatesScrapedTitleWhenH1Edited");

            // Flushing auto-titled page passes empty explicit title so NotesStore scrapes H1
            ExpectTrue(liveView.FlushIfDirty() && savedTitleArg.empty() &&
                           savedBodyArg == L"# Updated **Heading**\nDetails",
                       "NotesView_FlushAutoTitledPageDelegatesToH1");

            // Manually editing the Title locks in an explicit title
            SetWindowTextW(titleHwnd, L"My Custom Title");
            liveView.HandleCommand(MAKEWPARAM(NotesWorkspaceView::kCtrlIdTitle, EN_CHANGE),
                                   reinterpret_cast<LPARAM>(titleHwnd));
            SetWindowTextW(bodyHwnd, L"# Different H1\r\nDetails");
            liveView.HandleCommand(MAKEWPARAM(NotesWorkspaceView::kCtrlIdBody, EN_CHANGE),
                                   reinterpret_cast<LPARAM>(bodyHwnd));
            ExpectTrue(liveView.HasExplicitTitle() &&
                           liveView.CurrentTitleText() == L"My Custom Title",
                       "NotesView_ExplicitTitleNotOverwrittenByH1");

            // Clearing the Title box re-enables H1 auto-scraping
            SetWindowTextW(titleHwnd, L"");
            liveView.HandleCommand(MAKEWPARAM(NotesWorkspaceView::kCtrlIdTitle, EN_CHANGE),
                                   reinterpret_cast<LPARAM>(titleHwnd));
            ExpectTrue(!liveView.HasExplicitTitle(), "NotesView_ClearingTitleReenablesAutoScrape");
            ExpectTrue(liveView.FlushIfDirty() && liveView.CurrentTitleText() == L"Different H1",
                       "NotesView_FlushReScrapesH1AfterTitleCleared");
        }

        liveView.Shutdown();
        DestroyWindow(hiddenHost);
    }

    return gNotesViewFailures;
}
