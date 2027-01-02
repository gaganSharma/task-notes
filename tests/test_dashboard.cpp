#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/DashboardWindow.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gDashFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gDashFailures;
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

int RunDashboardTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::model;
    using namespace tasknotes::todo;
    gDashFailures = 0;

    // Window rect centering & clamping
    const RECT work{0, 0, 1920, 1040};
    const RECT centered = DashboardWindow::ComputeWindowRect(DashboardBounds{}, work, 96);
    ExpectTrue((centered.right - centered.left) == 780 && (centered.bottom - centered.top) == 540,
               "Dashboard_DefaultSize780x540");
    ExpectTrue(centered.left > 500 && centered.top > 200, "Dashboard_CenteredWhenUnset");

    // Tasks tab layout & hit-testing (bottom multi-line input + unified sidebar Pages region)
    const auto tasksLayout = DashboardWindow::ComputeLayout(780, 540, 96, DashboardTab::Tasks, 0, 1);
    ExpectTrue(tasksLayout.todoEditRect.right > tasksLayout.todoEditRect.left,
               "Dashboard_DirectTodoInputPresent");
    ExpectTrue(tasksLayout.todoInputBox.top > tasksLayout.todoListRect.bottom &&
                   tasksLayout.todoListRect.top > tasksLayout.headerRect.bottom,
               "Dashboard_TodoInputPositionedAtBottomBelowList");
    const auto tasksMultiLayout =
        DashboardWindow::ComputeLayout(780, 540, 96, DashboardTab::Tasks, 0, 3);
    ExpectTrue((tasksMultiLayout.todoInputBox.bottom - tasksMultiLayout.todoInputBox.top) >
                       (tasksLayout.todoInputBox.bottom - tasksLayout.todoInputBox.top) &&
                   tasksMultiLayout.todoInputBox.bottom == tasksLayout.todoInputBox.bottom &&
                   tasksMultiLayout.todoListRect.bottom < tasksLayout.todoListRect.bottom,
               "Dashboard_MultiLineInputGrowsUpwardFromBottom");
    ExpectTrue(tasksLayout.tabDailyBtn.top > tasksLayout.tabTasksBtn.bottom &&
                   tasksLayout.tabScratchpadBtn.top > tasksLayout.tabDailyBtn.bottom &&
                   tasksLayout.tabNotesBtn.top > tasksLayout.tabScratchpadBtn.bottom,
               "Dashboard_DailyAndScratchpadTabsBetweenTasksAndNotes");
    ExpectTrue(tasksLayout.newNoteBtn.left > tasksLayout.tabNotesBtn.right &&
                   tasksLayout.newNoteBtn.top == tasksLayout.tabNotesBtn.top,
               "Dashboard_InlinePlusButtonBesideNotesTab");
    ExpectTrue(tasksLayout.sidebarNotesBounds.top > tasksLayout.tabNotesBtn.bottom &&
                   tasksLayout.sidebarNotesBounds.bottom < tasksLayout.tabSettingsBtn.top,
               "Dashboard_UnifiedSidebarPagesRegionBetweenNotesAndSettings");
    ExpectTrue(tasksLayout.todoClearBtn.left > tasksLayout.headerRect.right &&
                   tasksLayout.todoClearBtn.left > tasksLayout.sidebarRect.right,
               "Dashboard_ClearDoneInTasksHeaderRow");
    ExpectTrue(tasksLayout.tabSettingsBtn.bottom < tasksLayout.exitBtn.top,
               "Dashboard_SettingsPinnedAboveExit");

    const int dailyTabCx = (tasksLayout.tabDailyBtn.left + tasksLayout.tabDailyBtn.right) / 2;
    const int dailyTabCy = (tasksLayout.tabDailyBtn.top + tasksLayout.tabDailyBtn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(dailyTabCx, dailyTabCy, DashboardTab::Tasks, tasksLayout).action ==
                   DashboardAction::SelectTabDaily,
               "Dashboard_HitTestSelectDailyTab");

    const int spTabCx = (tasksLayout.tabScratchpadBtn.left + tasksLayout.tabScratchpadBtn.right) / 2;
    const int spTabCy = (tasksLayout.tabScratchpadBtn.top + tasksLayout.tabScratchpadBtn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(spTabCx, spTabCy, DashboardTab::Tasks, tasksLayout).action ==
                   DashboardAction::SelectTabScratchpad,
               "Dashboard_HitTestSelectScratchpadTab");

    const int notesTabCx = (tasksLayout.tabNotesBtn.left + tasksLayout.tabNotesBtn.right) / 2;
    const int notesTabCy = (tasksLayout.tabNotesBtn.top + tasksLayout.tabNotesBtn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(notesTabCx, notesTabCy, DashboardTab::Tasks, tasksLayout).action ==
                   DashboardAction::SelectTabNotes,
               "Dashboard_HitTestSelectNotesTab");

    const int plusCx = (tasksLayout.newNoteBtn.left + tasksLayout.newNoteBtn.right) / 2;
    const int plusCy = (tasksLayout.newNoteBtn.top + tasksLayout.newNoteBtn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(plusCx, plusCy, DashboardTab::Tasks, tasksLayout).action ==
                   DashboardAction::NotesNewPage,
               "Dashboard_HitTestInlineNewNotePlus");

    std::vector<TodoItem> items = {
        {10, L"Review Windows 11 desktop notes", false},
        {11, L"Ship v1.0.0", true},
        {12, L"Multi-line task\nSecond line\nThird line", false},
    };
    int        todoTotalH = 0;
    const auto rows       = DashboardWindow::ComputeTodoRows(
        tasksLayout.todoListRect, items, 0, 96, &todoTotalH);
    ExpectTrue(rows.size() == 3 && todoTotalH > 0, "Dashboard_ComputesTodoRows");
    ExpectTrue((rows[2].rowRect.bottom - rows[2].rowRect.top) >
                   (rows[0].rowRect.bottom - rows[0].rowRect.top),
               "Dashboard_MultiLineTodoRowTallerThanSingleLine");

    const int chkCx  = (rows[0].checkRect.left + rows[0].checkRect.right) / 2;
    const int chkCy  = (rows[0].checkRect.top + rows[0].checkRect.bottom) / 2;
    const auto chkHit = DashboardWindow::HitTest(chkCx, chkCy, DashboardTab::Tasks, tasksLayout, rows);
    ExpectTrue(chkHit.action == DashboardAction::TodoToggleItem && chkHit.itemId == 10,
               "Dashboard_HitTestCheckboxTogglesItem");

    const int txtCx  = (rows[0].textRect.left + rows[0].textRect.right) / 2;
    const int txtCy  = (rows[0].textRect.top + rows[0].textRect.bottom) / 2;
    const auto txtHit = DashboardWindow::HitTest(txtCx, txtCy, DashboardTab::Tasks, tasksLayout, rows);
    ExpectTrue(txtHit.action == DashboardAction::TodoHoverRow && txtHit.itemId == 10,
               "Dashboard_ClickingTaskBodyDoesNotToggleComplete");

    const int delCx = (rows[0].deleteBtn.left + rows[0].deleteBtn.right) / 2;
    const int delCy = (rows[0].deleteBtn.top + rows[0].deleteBtn.bottom) / 2;
    const auto delHit = DashboardWindow::HitTest(delCx, delCy, DashboardTab::Tasks, tasksLayout, rows);
    ExpectTrue(delHit.action == DashboardAction::TodoDeleteItem && delHit.itemId == 10,
               "Dashboard_HitTestDeleteItem");

    // Scrollable Settings tab layout & hit-testing (top and scrolled bottom cards)
    const auto setTop = DashboardWindow::ComputeLayout(680, 520, 96, DashboardTab::Settings, 0);
    ExpectTrue(setTop.settingsTotalHeight > (setTop.settingsViewport.bottom - setTop.settingsViewport.top),
               "Dashboard_SettingsRequiresScrollAtDefaultHeight");

    const int onCx = (setTop.btnEnabledOn.left + setTop.btnEnabledOn.right) / 2;
    const int onCy = (setTop.btnEnabledOn.top + setTop.btnEnabledOn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(onCx, onCy, DashboardTab::Settings, setTop).action ==
                   DashboardAction::WidgetEnableOn,
               "Dashboard_SettingsHitTestEnableOn");

    const int autoCx = (setTop.btnThemeAuto.left + setTop.btnThemeAuto.right) / 2;
    const int autoCy = (setTop.btnThemeAuto.top + setTop.btnThemeAuto.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(autoCx, autoCy, DashboardTab::Settings, setTop).action ==
                   DashboardAction::WidgetThemeAuto,
               "Dashboard_SettingsHitTestThemeAuto");

    const auto setBottom =
        DashboardWindow::ComputeLayout(780, 540, 96, DashboardTab::Settings, 1400);
    const int size12Cx = (setBottom.btnNotesSize12.left + setBottom.btnNotesSize12.right) / 2;
    const int size12Cy = (setBottom.btnNotesSize12.top + setBottom.btnNotesSize12.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(size12Cx, size12Cy, DashboardTab::Settings, setBottom).action ==
                   DashboardAction::NotesFontSize12,
               "Dashboard_SettingsScrolledHitTestNotesSizeCard");
    const int mdOffCx = (setBottom.btnNotesMarkdownOff.left + setBottom.btnNotesMarkdownOff.right) / 2;
    const int mdOffCy = (setBottom.btnNotesMarkdownOff.top + setBottom.btnNotesMarkdownOff.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(mdOffCx, mdOffCy, DashboardTab::Settings, setBottom).action ==
                   DashboardAction::NotesMarkdownOff,
               "Dashboard_SettingsScrolledHitTestNotesMarkdownCard");

    // Headless 32-bit DIB rendering verification for Tasks, Notes & Settings tabs
    DashboardWindow    dash;
    DashboardViewModel vm{};
    vm.todos       = &items;
    vm.systemTheme = SystemTheme::Dark;
    vm.dpiScale    = 96;

    DibSurface tasksSurf(780, 540);
    ExpectTrue(dash.PaintToDc(tasksSurf.dc, 780, 540, vm), "Dashboard_PaintTasksTabSucceeds");

    std::vector<tasknotes::notes::NotePageMeta> samplePages = {
        {1, L"Scratchpad", L"Quick note preview", 1700000000, 1700000100, true, 18},
    };
    vm.config.dashboardTab = DashboardTab::Notes;
    vm.totalNotesCount     = samplePages.size();
    vm.notes.pages         = &samplePages;
    vm.notes.activePageId  = 1;
    DibSurface notesSurf(780, 540);
    ExpectTrue(dash.PaintToDc(notesSurf.dc, 780, 540, vm), "Dashboard_PaintNotesTabSucceeds");

    vm.config.dashboardTab   = DashboardTab::Scratchpad;
    vm.scratchpad.hasContent = true;
    vm.scratchpad.stats      = {1, 5, 2, 10};
    DibSurface scratchpadSurf(780, 540);
    ExpectTrue(dash.PaintToDc(scratchpadSurf.dc, 780, 540, vm),
               "Dashboard_PaintScratchpadTabSucceeds");

    std::vector<tasknotes::schedule::DailyScheduledTask> sampleDaily = {
        {1, L"Morning standup prep", true, L"2027-01-02"},
    };
    vm.config.dashboardTab  = DashboardTab::Daily;
    vm.daily.scheduledTasks = &sampleDaily;
    vm.daily.todayYmd       = L"2027-01-02";
    DibSurface dailySurf(780, 540);
    ExpectTrue(dash.PaintToDc(dailySurf.dc, 780, 540, vm), "Dashboard_PaintDailyTabSucceeds");

    vm.config.dashboardTab = DashboardTab::Settings;
    DibSurface settingsSurf(780, 540);
    ExpectTrue(dash.PaintToDc(settingsSurf.dc, 780, 540, vm), "Dashboard_PaintSettingsTabSucceeds");
    const auto pal = DashboardWindow::GetPaletteForTheme(SystemTheme::Dark);
    ExpectTrue(settingsSurf.PixelAt(4, 4) == pal.sidebarBackground,
               "Dashboard_SidebarColorMatchesPalette");

    return gDashFailures;
}
