#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/DesktopNotesWidget.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gNotesFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gNotesFailures;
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

    COLORREF PixelAt(int x, int y) const noexcept {
        const uint32_t bgra = pixels[y * width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    }
};

} // namespace

int RunDesktopNotesTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::model;
    using namespace tasknotes::todo;
    gNotesFailures = 0;

    // Effective theme resolution
    ExpectTrue(DesktopNotesWidget::ResolveEffectiveTheme(WidgetThemeMode::Auto, SystemTheme::Light) ==
                   SystemTheme::Light,
               "DesktopNotes_ThemeAutoFollowsSystem");
    ExpectTrue(DesktopNotesWidget::ResolveEffectiveTheme(WidgetThemeMode::Dark, SystemTheme::Light) ==
                   SystemTheme::Dark,
               "DesktopNotes_ThemeForcedDark");
    ExpectTrue(DesktopNotesWidget::ResolveEffectiveTheme(WidgetThemeMode::Light, SystemTheme::Dark) ==
                   SystemTheme::Light,
               "DesktopNotes_ThemeForcedLight");

    // Size presets & DPI scaling
    const auto szCompact = DesktopNotesWidget::ComputeSizePx(WidgetSizePreset::Compact, 96);
    const auto szMedium  = DesktopNotesWidget::ComputeSizePx(WidgetSizePreset::Medium, 96);
    const auto szLarge   = DesktopNotesWidget::ComputeSizePx(WidgetSizePreset::Large, 96);
    const auto szMed144  = DesktopNotesWidget::ComputeSizePx(WidgetSizePreset::Medium, 144);
    ExpectTrue(szCompact.width < szMedium.width && szMedium.width < szLarge.width,
               "DesktopNotes_SizePresetsIncrease");
    ExpectTrue(szMed144.width == 450 && szMed144.height == 570, "DesktopNotes_150DpiScaling");

    // Opacity mapping
    ExpectTrue(DesktopNotesWidget::OpacityPercentToAlpha(100) == 255, "DesktopNotes_Opacity100");
    ExpectTrue(DesktopNotesWidget::OpacityPercentToAlpha(75) == 191, "DesktopNotes_Opacity75");
    ExpectTrue(DesktopNotesWidget::OpacityPercentToAlpha(10) == 191, "DesktopNotes_OpacityClampsMin");

    // Default top-right homescreen anchoring & offscreen clamping
    const RECT work{0, 0, 1920, 1040};
    const RECT defRc = DesktopNotesWidget::ComputeWidgetRect(
        tasknotes::constants::kUnsetWindowCoord,
        tasknotes::constants::kUnsetWindowCoord,
        WidgetSizePreset::Medium,
        work,
        96);
    ExpectTrue(defRc.right == 1920 - 24 && defRc.top == 24, "DesktopNotes_DefaultTopRightAnchor");

    const RECT clampedRc =
        DesktopNotesWidget::ComputeWidgetRect(5000, -200, WidgetSizePreset::Medium, work, 96);
    ExpectTrue(clampedRc.right <= work.right && clampedRc.top >= work.top,
               "DesktopNotes_ClampsInsideWorkArea");

    // Filtering Pending Only vs Show Completed
    std::vector<TodoItem> items = {
        {1, L"Finish Q4 architecture document and share with team", false},
        {2, L"Completed item", true},
        {3, L"Buy groceries", false},
    };
    const auto pendingOnly = DesktopNotesWidget::FilterItems(items, false);
    const auto allItems    = DesktopNotesWidget::FilterItems(items, true);
    ExpectTrue(pendingOnly.size() == 2, "DesktopNotes_FilterPendingOnly");
    ExpectTrue(allItems.size() == 3, "DesktopNotes_FilterShowCompleted");

    // Layout, row rects, and hit-testing
    const auto layout = DesktopNotesWidget::ComputeLayout(300, 380, 96);
    int        totalH = 0;
    const auto rows   = DesktopNotesWidget::ComputeNoteRows(layout.listRect, pendingOnly, 0, 96, &totalH);
    ExpectTrue(rows.size() == 2 && totalH > 0, "DesktopNotes_ComputesNoteRows");

    const int openCx = (layout.openDashboardBtn.left + layout.openDashboardBtn.right) / 2;
    const int openCy = (layout.openDashboardBtn.top + layout.openDashboardBtn.bottom) / 2;
    ExpectTrue(DesktopNotesWidget::HitTest(openCx, openCy, layout, rows).action ==
                   DesktopNotesAction::OpenDashboard,
               "DesktopNotes_HitTestOpenDashboard");

    const int chkCx  = (rows[0].checkRect.left + rows[0].checkRect.right) / 2;
    const int chkCy  = (rows[0].checkRect.top + rows[0].checkRect.bottom) / 2;
    const auto chkHit = DesktopNotesWidget::HitTest(chkCx, chkCy, layout, rows);
    ExpectTrue(chkHit.action == DesktopNotesAction::ToggleItem && chkHit.itemId == 1,
               "DesktopNotes_HitTestCheckboxTogglesCorrectId");

    const int textCx  = (rows[0].textRect.left + rows[0].textRect.right) / 2;
    const int textCy  = (rows[0].textRect.top + rows[0].textRect.bottom) / 2;
    const auto txtHit = DesktopNotesWidget::HitTest(textCx, textCy, layout, rows);
    ExpectTrue(txtHit.action == DesktopNotesAction::None,
               "DesktopNotes_ClickingTaskContainerDoesNotToggle");

    // Headless 32-bit DIB rendering verification (Dark & Light Windows 11 palettes)
    DesktopNotesWidget widget;
    DesktopNotesViewModel vm{};
    vm.items       = &items;
    vm.systemTheme = SystemTheme::Dark;
    vm.themeMode   = WidgetThemeMode::Auto;
    vm.dpiScale    = 96;

    DibSurface darkSurf(300, 380);
    ExpectTrue(widget.PaintToDc(darkSurf.dc, 300, 380, vm), "DesktopNotes_PaintDarkDibSucceeds");
    const auto darkPal = DesktopNotesWidget::GetPaletteForTheme(SystemTheme::Dark);
    ExpectTrue(darkSurf.PixelAt(2, 2) == darkPal.background, "DesktopNotes_DarkBgMatchesPalette");

    int nonBgPixels = 0;
    for (int y = 0; y < 380; ++y) {
        for (int x = 0; x < 300; ++x) {
            if (darkSurf.PixelAt(x, y) != darkPal.background) {
                ++nonBgPixels;
            }
        }
    }
    ExpectTrue(nonBgPixels > 5000, "DesktopNotes_DarkRendersCardsAndText");

    vm.themeMode = WidgetThemeMode::Light;
    DibSurface lightSurf(300, 380);
    ExpectTrue(widget.PaintToDc(lightSurf.dc, 300, 380, vm), "DesktopNotes_PaintLightDibSucceeds");
    const auto lightPal = DesktopNotesWidget::GetPaletteForTheme(SystemTheme::Light);
    ExpectTrue(lightSurf.PixelAt(2, 2) == lightPal.background, "DesktopNotes_LightBgMatchesPalette");

    // Overflowing task list: cards never overlap the draggable scrollbar hit track, and dragging paints accent thumb
    std::vector<TodoItem> manyItems;
    for (uint64_t i = 1; i <= 15; ++i) {
        manyItems.push_back({i, L"Task item #" + std::to_wstring(i) + L" with wrapped text", false});
    }
    const auto manyPtrs = DesktopNotesWidget::FilterItems(manyItems, false);
    int        manyH    = 0;
    const auto manyRows = DesktopNotesWidget::ComputeNoteRows(layout.listRect, manyPtrs, 0, 96, &manyH);
    const auto sbMetrics =
        ScrollHelper::ComputeMetrics(layout.listRect, manyH, 0, 96, true);
    ExpectTrue(sbMetrics.visible && !manyRows.empty() &&
                   manyRows[0].rowRect.right < sbMetrics.trackHitRect.left,
               "DesktopNotes_CardsDoNotOverlapScrollbarHitZone");

    DesktopNotesViewModel dragVm{};
    dragVm.items             = &manyItems;
    dragVm.systemTheme       = SystemTheme::Dark;
    dragVm.themeMode         = WidgetThemeMode::Dark;
    dragVm.dpiScale          = 96;
    dragVm.scrollbarHovered  = true;
    dragVm.scrollbarDragging = true;
    DibSurface dragSurf(300, 380);
    ExpectTrue(widget.PaintToDc(dragSurf.dc, 300, 380, dragVm),
               "DesktopNotes_PaintDraggingScrollbarSucceeds");
    const int sbCx = (sbMetrics.thumbDrawRect.left + sbMetrics.thumbDrawRect.right) / 2;
    const int sbCy = (sbMetrics.thumbDrawRect.top + sbMetrics.thumbDrawRect.bottom) / 2;
    ExpectTrue(dragSurf.PixelAt(sbCx, sbCy) == darkPal.accent,
               "DesktopNotes_DraggingThumbUsesAccentColor");

    // Right Quick-Access Sidebar adjacent to scrollbar: non-overlapping geometry, icon hit-testing, and tooltips
    ExpectTrue(layout.sidebarRect.left > layout.listRect.right &&
                   layout.sidebarDividerX >= layout.listRect.right &&
                   layout.sidebarDividerX <= layout.sidebarRect.left &&
                   layout.sidebarRect.right < 300,
               "DesktopNotes_RightSidebarAdjacentToScrollbar");
    ExpectTrue(sbMetrics.trackHitRect.right < layout.sidebarRect.left,
               "DesktopNotes_ScrollbarDoesNotOverlapRightSidebar");
    ExpectTrue(layout.btnNewTask.bottom < layout.btnNewNote.top &&
                   layout.btnNewNote.bottom < layout.btnToggleScratchpad.top &&
                   layout.btnToggleScratchpad.bottom < layout.btnClearScratchpad.top,
               "DesktopNotes_RightSidebarIconsStackedCleanly");

    auto midX = [](const RECT& r) { return (r.left + r.right) / 2; };
    auto midY = [](const RECT& r) { return (r.top + r.bottom) / 2; };

    ExpectTrue(DesktopNotesWidget::HitTest(midX(layout.btnNewTask), midY(layout.btnNewTask), layout, manyRows).action ==
                   DesktopNotesAction::CreateNewTask,
               "DesktopNotes_HitTestSidebarNewTask");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(layout.btnNewNote), midY(layout.btnNewNote), layout, manyRows).action ==
                   DesktopNotesAction::CreateNewNote,
               "DesktopNotes_HitTestSidebarNewNote");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(layout.btnToggleScratchpad),
                                           midY(layout.btnToggleScratchpad),
                                           layout,
                                           manyRows)
                       .action == DesktopNotesAction::ToggleScratchpadMode,
               "DesktopNotes_HitTestSidebarToggleScratchpad");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(layout.btnClearScratchpad),
                                           midY(layout.btnClearScratchpad),
                                           layout,
                                           manyRows,
                                           WidgetViewMode::Tasks)
                       .action == DesktopNotesAction::None,
               "DesktopNotes_ClearBtnHiddenInTasksMode");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(layout.btnClearScratchpad),
                                           midY(layout.btnClearScratchpad),
                                           layout,
                                           manyRows,
                                           WidgetViewMode::Scratchpad)
                       .action == DesktopNotesAction::ClearScratchpad,
               "DesktopNotes_HitTestClearBtnInScratchpadMode");
    ExpectTrue(DesktopNotesWidget::HitTest(chkCx, chkCy, layout, rows, WidgetViewMode::Scratchpad).action ==
                   DesktopNotesAction::None,
               "DesktopNotes_TaskRowsIgnoredInScratchpadMode");

    ExpectTrue(DesktopNotesWidget::GetTooltipForAction(DesktopNotesAction::CreateNewTask,
                                                       WidgetViewMode::Tasks) != nullptr &&
                   DesktopNotesWidget::GetTooltipForAction(DesktopNotesAction::ToggleScratchpadMode,
                                                           WidgetViewMode::Scratchpad) != nullptr,
               "DesktopNotes_TooltipsProvidedForSidebarIcons");

    // Hover & active accent paint checks on right sidebar icons
    DesktopNotesViewModel spActiveVm{};
    spActiveVm.items                = &items;
    spActiveVm.viewMode             = WidgetViewMode::Scratchpad;
    spActiveVm.scratchpadHasContent = true;
    spActiveVm.systemTheme          = SystemTheme::Dark;
    spActiveVm.themeMode            = WidgetThemeMode::Dark;
    spActiveVm.dpiScale             = 96;
    DibSurface spSurf(300, 380);
    ExpectTrue(widget.PaintToDc(spSurf.dc, 300, 380, spActiveVm),
               "DesktopNotes_PaintScratchpadSidebarActiveSucceeds");
    ExpectTrue(spSurf.PixelAt(midX(layout.btnToggleScratchpad),
                              layout.btnToggleScratchpad.top + 3) == darkPal.accent,
               "DesktopNotes_ScratchpadToggleUsesAccentWhenActive");
    ExpectTrue(spSurf.PixelAt(layout.scratchpadBoxRect.left + 8,
                              layout.scratchpadBoxRect.top + 8) == darkPal.inputBg,
               "DesktopNotes_ScratchpadModePaintsEditorFrame");

    // Light theme Scratchpad mode paint check
    spActiveVm.themeMode = WidgetThemeMode::Light;
    DibSurface spLightSurf(300, 380);
    ExpectTrue(widget.PaintToDc(spLightSurf.dc, 300, 380, spActiveVm),
               "DesktopNotes_PaintScratchpadLightSucceeds");

    // Multi-line task with explicit '\n' newlines produces taller card row
    std::vector<TodoItem> mlItems = {
        {10, L"Short task", false},
        {11, L"Line 1\nLine 2\nLine 3", false},
    };
    const auto mlPtrs = DesktopNotesWidget::FilterItems(mlItems, false);
    const auto mlRows = DesktopNotesWidget::ComputeNoteRows(layout.listRect, mlPtrs, 0, 96);
    ExpectTrue(mlRows.size() == 2 &&
                   (mlRows[1].rowRect.bottom - mlRows[1].rowRect.top) >
                       (mlRows[0].rowRect.bottom - mlRows[0].rowRect.top),
               "DesktopNotes_MultiLineTaskRowTallerThanSingleLine");

    // Collapsible bottom New Task input bar layout, auto-grow, hit-testing, tooltip & paint
    const auto inputLayout1 = DesktopNotesWidget::ComputeLayout(300, 380, 96, true, 1);
    const auto inputLayout3 = DesktopNotesWidget::ComputeLayout(300, 380, 96, true, 3);
    ExpectTrue(inputLayout1.taskInputBox.top > inputLayout1.listRect.bottom &&
                   inputLayout1.taskAcceptBtn.left > inputLayout1.taskInputBox.right &&
                   inputLayout1.taskAcceptBtn.right < inputLayout1.sidebarRect.left &&
                   inputLayout1.listRect.bottom < layout.listRect.bottom,
               "DesktopNotes_CollapsibleTaskInputBelowListLeftOfSidebar");
    ExpectTrue((inputLayout3.taskInputBox.bottom - inputLayout3.taskInputBox.top) >
                       (inputLayout1.taskInputBox.bottom - inputLayout1.taskInputBox.top) &&
                   inputLayout3.taskInputBox.bottom == inputLayout1.taskInputBox.bottom,
               "DesktopNotes_CollapsibleTaskInputGrowsUpward");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(inputLayout1.taskAcceptBtn),
                                           midY(inputLayout1.taskAcceptBtn),
                                           inputLayout1,
                                           rows,
                                           WidgetViewMode::Tasks,
                                           true)
                       .action == DesktopNotesAction::AcceptTaskInput,
               "DesktopNotes_HitTestAcceptTaskInputWhenVisible");
    ExpectTrue(DesktopNotesWidget::HitTest(midX(inputLayout1.taskAcceptBtn),
                                           midY(inputLayout1.taskAcceptBtn),
                                           inputLayout1,
                                           rows,
                                           WidgetViewMode::Tasks,
                                           false)
                       .action == DesktopNotesAction::None,
               "DesktopNotes_AcceptTaskInputIgnoredWhenHidden");
    ExpectTrue(std::wstring(DesktopNotesWidget::GetTooltipForAction(
                   DesktopNotesAction::CreateNewTask, WidgetViewMode::Tasks, true)) ==
                   L"Close New Task",
               "DesktopNotes_TooltipUpdatesWhenTaskInputVisible");

    DesktopNotesViewModel inputVm{};
    inputVm.items            = &items;
    inputVm.taskInputVisible = true;
    inputVm.taskInputLines   = 2;
    inputVm.systemTheme      = SystemTheme::Dark;
    inputVm.themeMode        = WidgetThemeMode::Dark;
    inputVm.dpiScale         = 96;
    DibSurface inputSurf(300, 380);
    ExpectTrue(widget.PaintToDc(inputSurf.dc, 300, 380, inputVm),
               "DesktopNotes_PaintWithTaskInputVisibleSucceeds");
    ExpectTrue(inputSurf.PixelAt(midX(inputLayout1.btnNewTask), inputLayout1.btnNewTask.top + 3) ==
                   darkPal.accent,
               "DesktopNotes_NewTaskIconUsesAccentWhenInputOpen");

    // Live Win32 widget smoke test: embedded Scratchpad & collapsible inline New Task input
    DesktopNotesWidget liveWidget;
    std::wstring       addedTaskText;
    ExpectTrue(liveWidget.Initialize(
                   GetModuleHandleW(nullptr),
                   {},
                   {},
                   {},
                   [&](const std::wstring& txt) { addedTaskText = txt; }),
               "DesktopNotes_LiveInitializeCreatesScratchpadEditor");
    ExpectTrue(liveWidget.GetScratchpadText().empty(),
               "DesktopNotes_LiveScratchpadStartsEmpty");
    liveWidget.SetScratchpadText(L"Widget temp note\nLine 2");
    ExpectTrue(liveWidget.GetScratchpadText() == L"Widget temp note\nLine 2",
               "DesktopNotes_LiveScratchpadInMemoryRoundTrip");
    liveWidget.SetScratchpadText(L"");
    ExpectTrue(liveWidget.GetScratchpadText().empty(),
               "DesktopNotes_LiveScratchpadClearEmptiesText");

    ExpectTrue(!liveWidget.IsTaskInputVisible(), "DesktopNotes_TaskInputHiddenByDefault");
    liveWidget.ShowTaskInput();
    ExpectTrue(liveWidget.IsTaskInputVisible(), "DesktopNotes_ShowTaskInputRevealsControl");
    HWND taskEdit = GetDlgItem(liveWidget.GetHwnd(), DesktopNotesWidget::kCtrlIdTaskInput);
    ExpectTrue(taskEdit != nullptr, "DesktopNotes_TaskInputControlAccessible");
    if (taskEdit != nullptr) {
        SetWindowTextW(taskEdit, L"Widget line 1\r\nWidget line 2");
        liveWidget.CommitTaskInput();
        ExpectTrue(!liveWidget.IsTaskInputVisible() &&
                       addedTaskText == L"Widget line 1\r\nWidget line 2",
                   "DesktopNotes_CommitTaskInputSubmitsAndAutoHides");
    }
    liveWidget.ToggleTaskInput();
    ExpectTrue(liveWidget.IsTaskInputVisible(), "DesktopNotes_ToggleTaskInputOpens");
    liveWidget.ToggleTaskInput();
    ExpectTrue(!liveWidget.IsTaskInputVisible(), "DesktopNotes_ToggleTaskInputCloses");
    liveWidget.Shutdown();

    return gNotesFailures;
}
