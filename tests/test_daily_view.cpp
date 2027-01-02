#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/DailyScheduleView.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gDailyViewFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gDailyViewFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct DailyDibSurface {
    HDC       dc     = nullptr;
    HBITMAP   bmp    = nullptr;
    HGDIOBJ   oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    int       width  = 0;
    int       height = 0;

    DailyDibSurface(int w, int h) : width(w), height(h) {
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

    ~DailyDibSurface() {
        if (dc != nullptr) {
            if (oldBmp != nullptr) SelectObject(dc, oldBmp);
            if (bmp != nullptr) DeleteObject(bmp);
            DeleteDC(dc);
        }
    }
};

} // namespace

int RunDailyViewTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::model;
    using namespace tasknotes::schedule;
    gDailyViewFailures = 0;

    // 1. Scheduled sub-view layout invariants (96 DPI & auto-grow input)
    const RECT pane{226, 14, 766, 526};
    const auto schedLayout1 = DailyScheduleView::ComputeLayout(pane, 96, DailySubView::Scheduled, 1);
    const auto schedLayout3 = DailyScheduleView::ComputeLayout(pane, 96, DailySubView::Scheduled, 3);

    ExpectTrue(schedLayout1.headerRect.left == pane.left &&
                   schedLayout1.headerRect.right < schedLayout1.refreshTodayBtn.left &&
                   schedLayout1.refreshTodayBtn.right == pane.right,
               "DailyView_HeaderAndRefreshNonOverlapping");
    ExpectTrue(schedLayout1.subScheduledBtn.top > schedLayout1.headerRect.bottom &&
                   schedLayout1.subScheduledBtn.right < schedLayout1.subHistoryBtn.left,
               "DailyView_SegmentedSubViewButtonsNonOverlapping");
    ExpectTrue(schedLayout1.scheduledListRect.top > schedLayout1.subScheduledBtn.bottom &&
                   schedLayout1.scheduledListRect.bottom < schedLayout1.inputBoxRect.top &&
                   schedLayout1.inputBoxRect.bottom == pane.bottom,
               "DailyView_BottomInputAnchoredBelowScheduledList");
    ExpectTrue((schedLayout3.inputBoxRect.bottom - schedLayout3.inputBoxRect.top) >
                   (schedLayout1.inputBoxRect.bottom - schedLayout1.inputBoxRect.top) &&
                   schedLayout3.scheduledListRect.bottom < schedLayout1.scheduledListRect.bottom,
               "DailyView_BottomInputGrowsUpwardForMultiline");

    // 2. History sub-view layout invariants
    const auto histLayout = DailyScheduleView::ComputeLayout(pane, 96, DailySubView::History, 1);
    ExpectTrue(histLayout.prevDateBtn.right < histLayout.dateLabelRect.left &&
                   histLayout.dateLabelRect.right < histLayout.nextDateBtn.left &&
                   histLayout.nextDateBtn.right < histLayout.todayBtn.left,
               "DailyView_HistoryDateNavOrderedLeftToRight");
    ExpectTrue(histLayout.summaryStripRect.top > histLayout.dateNavBarRect.bottom &&
                   histLayout.historyListRect.top > histLayout.summaryStripRect.bottom &&
                   histLayout.historyListRect.bottom == pane.bottom,
               "DailyView_HistoryStripAndListStackedCleanly");

    // 3. Scheduled rows & hit-testing (toggle, delete, row hover, refresh, sub-views, add)
    std::vector<DailyScheduledTask> tasks = {
        {1, L"Morning review\nCheck calendar", true, L"2027-01-02"},
        {2, L"Evening journal", false, L"2027-01-01"},
    };
    std::vector<DailyTaskStats> stats = {
        {5, 4, true, true},
        {3, 2, false, false},
    };
    int        schedTotalH = 0;
    const auto schedRows =
        DailyScheduleView::ComputeScheduledRows(schedLayout1.scheduledListRect, tasks, 0, 96, &schedTotalH);
    ExpectTrue(schedRows.size() == 2 && schedTotalH > 0, "DailyView_ComputesScheduledRows");
    ExpectTrue((schedRows[0].rowRect.bottom - schedRows[0].rowRect.top) >
                   (schedRows[1].rowRect.bottom - schedRows[1].rowRect.top),
               "DailyView_MultilineScheduledRowIsTaller");

    const int togCx = (schedRows[0].toggleBtn.left + schedRows[0].toggleBtn.right) / 2;
    const int togCy = (schedRows[0].toggleBtn.top + schedRows[0].toggleBtn.bottom) / 2;
    const auto hitToggle = DailyScheduleView::HitTest(
        togCx, togCy, DailySubView::Scheduled, true, schedLayout1, schedRows, {}, false, false);
    ExpectTrue(hitToggle.action == DailyViewAction::ToggleScheduledTask && hitToggle.itemId == 1,
               "DailyView_HitTestToggleScheduledTask");

    const int delCx = (schedRows[1].deleteBtn.left + schedRows[1].deleteBtn.right) / 2;
    const int delCy = (schedRows[1].deleteBtn.top + schedRows[1].deleteBtn.bottom) / 2;
    const auto hitDel = DailyScheduleView::HitTest(
        delCx, delCy, DailySubView::Scheduled, true, schedLayout1, schedRows, {}, false, false);
    ExpectTrue(hitDel.action == DailyViewAction::DeleteScheduledTask && hitDel.itemId == 2,
               "DailyView_HitTestDeleteScheduledTask");

    const int accCx = (schedLayout1.acceptBtn.left + schedLayout1.acceptBtn.right) / 2;
    const int accCy = (schedLayout1.acceptBtn.top + schedLayout1.acceptBtn.bottom) / 2;
    const auto hitAdd = DailyScheduleView::HitTest(
        accCx, accCy, DailySubView::Scheduled, true, schedLayout1, schedRows, {}, false, false);
    ExpectTrue(hitAdd.action == DailyViewAction::AddScheduledTask,
               "DailyView_HitTestAddScheduledTask");

    const auto hitHidden = DailyScheduleView::HitTest(
        accCx, accCy, DailySubView::Scheduled, false, schedLayout1, schedRows, {}, false, false);
    ExpectTrue(hitHidden.action == DailyViewAction::None, "DailyView_HitTestIgnoredWhenHidden");

    // 4. History summary pills (chronological left->right) & date nav hit-testing
    std::vector<DailyDaySummary> summaries = {
        {L"2027-01-02", 2, 1}, // newest (index 0)
        {L"2027-01-01", 2, 2}, // older (index 1)
    };
    const auto pills = DailyScheduleView::ComputeSummaryPills(histLayout.summaryStripRect, summaries, 96);
    ExpectTrue(pills.size() == 2 && pills[0].summaryIndex == 1 && pills[1].summaryIndex == 0 &&
                   pills[0].pillRect.right < pills[1].pillRect.left,
               "DailyView_SummaryPillsOrderedOldestToNewest");

    const int pill0Cx = (pills[0].pillRect.left + pills[0].pillRect.right) / 2;
    const int pill0Cy = (pills[0].pillRect.top + pills[0].pillRect.bottom) / 2;
    const auto hitPill = DailyScheduleView::HitTest(
        pill0Cx, pill0Cy, DailySubView::History, true, histLayout, {}, pills, true, false);
    ExpectTrue(hitPill.action == DailyViewAction::SelectSummaryDate && hitPill.summaryIndex == 1,
               "DailyView_HitTestSummaryPill");

    const int prevCx = (histLayout.prevDateBtn.left + histLayout.prevDateBtn.right) / 2;
    const int prevCy = (histLayout.prevDateBtn.top + histLayout.prevDateBtn.bottom) / 2;
    const int nextCx = (histLayout.nextDateBtn.left + histLayout.nextDateBtn.right) / 2;
    const int nextCy = (histLayout.nextDateBtn.top + histLayout.nextDateBtn.bottom) / 2;
    ExpectTrue(DailyScheduleView::HitTest(
                   prevCx, prevCy, DailySubView::History, true, histLayout, {}, pills, true, false)
                       .action == DailyViewAction::PrevDate,
               "DailyView_HitTestPrevDateWhenEnabled");
    ExpectTrue(DailyScheduleView::HitTest(
                   nextCx, nextCy, DailySubView::History, true, histLayout, {}, pills, true, false)
                       .action == DailyViewAction::None,
               "DailyView_HitTestNextDateDisabled");

    // 5. History rows computation
    std::vector<DailyTaskRecord> records = {
        {L"2027-01-02", 1, L"Morning review\nCheck calendar", true, 100},
        {L"2027-01-02", 2, L"Evening journal", false, 100},
    };
    int        histTotalH = 0;
    const auto histRows =
        DailyScheduleView::ComputeHistoryRows(histLayout.historyListRect, records, 0, 96, &histTotalH);
    ExpectTrue(histRows.size() == 2 && histTotalH > 0, "DailyView_ComputesHistoryRows");

    // 6. Headless PaintToDc verification (Dark & Light, Scheduled & History)
    DailyScheduleView      view;
    DailyScheduleViewModel vm{};
    vm.subView         = DailySubView::Scheduled;
    vm.scheduledTasks  = &tasks;
    vm.scheduledStats  = &stats;
    vm.historyRecords  = &records;
    vm.recentSummaries = &summaries;
    vm.todayYmd        = L"2027-01-02";
    vm.selectedDateYmd = L"2027-01-02";
    vm.canGoPrevDate   = true;
    vm.canGoNextDate   = false;
    vm.systemTheme     = SystemTheme::Dark;
    vm.dpiScale        = 96;
    vm.hovered         = {DailyViewAction::ToggleScheduledTask, 1, 0};

    DailyDibSurface darkSurf(780, 540);
    ExpectTrue(view.PaintToDc(darkSurf.dc, pane, true, vm),
               "DailyView_PaintScheduledDarkSucceeds");
    ExpectTrue(!view.PaintToDc(darkSurf.dc, pane, false, vm),
               "DailyView_PaintSkippedWhenHidden");

    vm.subView     = DailySubView::History;
    vm.systemTheme = SystemTheme::Light;
    vm.dpiScale    = 144;
    vm.hovered     = {DailyViewAction::SelectSummaryDate, 0, 1};
    DailyDibSurface lightSurf(1170, 810);
    ExpectTrue(view.PaintToDc(lightSurf.dc, RECT{340, 21, 1149, 789}, true, vm),
               "DailyView_PaintHistoryLightHiDpiSucceeds");

    // 7. Live Win32 hidden-host smoke test
    HWND hiddenHost = CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 0, 0, 500, 420, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ExpectTrue(hiddenHost != nullptr, "DailyView_CreateHiddenHost");
    if (hiddenHost != nullptr) {
        DailyScheduleView liveView;
        DailyViewAction   lastAction = DailyViewAction::None;
        std::wstring      lastDate;
        std::wstring      lastAdded;
        ExpectTrue(liveView.Initialize(
                       hiddenHost,
                       GetModuleHandleW(nullptr),
                       [&](DailyViewAction act, uint64_t /*id*/, const std::wstring& dt) {
                           lastAction = act;
                           lastDate   = dt;
                       },
                       [&](const std::wstring& txt) { lastAdded = txt; }),
                   "DailyView_LiveInitializeSucceeds");

        vm.subView  = DailySubView::History;
        vm.dpiScale = 96;
        liveView.UpdateView(vm, RECT{10, 10, 490, 410}, true);

        const auto liveLayout =
            DailyScheduleView::ComputeLayout(RECT{10, 10, 490, 410}, 96, DailySubView::History, 1);
        const auto livePills =
            DailyScheduleView::ComputeSummaryPills(liveLayout.summaryStripRect, summaries, 96);
        const int clickX = (livePills[0].pillRect.left + livePills[0].pillRect.right) / 2;
        const int clickY = (livePills[0].pillRect.top + livePills[0].pillRect.bottom) / 2;
        ExpectTrue(liveView.HandleLButtonUp(clickX, clickY),
                   "DailyView_LiveSummaryPillClickHandled");
        ExpectTrue(lastAction == DailyViewAction::SelectSummaryDate && lastDate == L"2027-01-01",
                   "DailyView_LiveSummaryPillForwardsDate");

        liveView.Shutdown();
        DestroyWindow(hiddenHost);
    }

    return gDailyViewFailures;
}
