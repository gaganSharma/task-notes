#include "tasknotes/ui/DailyScheduleView.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace tasknotes::ui {

namespace {

constexpr int  kMaxDailyInputChars = 4096;
constexpr int  kMaxDailyInputLines = 3;
constexpr int  kBaseRowHeight      = 40;
constexpr UINT kNotifyCommitInput  = 0x7F01;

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

int EstimateWrappedRowHeight(const std::wstring& text, int textWidthPx, int dpi) noexcept {
    const int padY      = ScaleByDpi(9, dpi);
    const int lineH     = ScaleByDpi(18, dpi);
    const int minRowH   = ScaleByDpi(kBaseRowHeight, dpi);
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

std::wstring FormatShortDayLabel(const std::wstring& dateYmd, const std::wstring& todayYmd) {
    if (!todayYmd.empty() && dateYmd == todayYmd) {
        return L"Today";
    }
    if (dateYmd.size() == 10 && dateYmd[4] == L'-' && dateYmd[7] == L'-') {
        static constexpr const wchar_t* kMonths[12] = {L"Jan", L"Feb", L"Mar", L"Apr",
                                                       L"May", L"Jun", L"Jul", L"Aug",
                                                       L"Sep", L"Oct", L"Nov", L"Dec"};
        const int m = (dateYmd[5] - L'0') * 10 + (dateYmd[6] - L'0');
        const int d = (dateYmd[8] - L'0') * 10 + (dateYmd[9] - L'0');
        if (m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            return std::wstring(kMonths[m - 1]) + L" " + std::to_wstring(d);
        }
    }
    return dateYmd;
}

bool HasNonWhitespace(const std::wstring& text) noexcept {
    for (wchar_t ch : text) {
        if (ch != L' ' && ch != L'\t' && ch != L'\r' && ch != L'\n') {
            return true;
        }
    }
    return false;
}

} // namespace

DailyScheduleView::~DailyScheduleView() {
    Shutdown();
}

bool DailyScheduleView::Initialize(HWND            hostHwnd,
                                   HINSTANCE       instance,
                                   ActionCallback  onAction,
                                   AddTaskCallback onAddTask) {
    Shutdown();
    hostHwnd_  = hostHwnd;
    instance_  = instance;
    onAction_  = std::move(onAction);
    onAddTask_ = std::move(onAddTask);

    if (hostHwnd_ == nullptr || !IsWindow(hostHwnd_)) {
        return false;
    }

    editHwnd_ = CreateWindowExW(0,
                                L"EDIT",
                                L"",
                                WS_CHILD | ES_LEFT | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL,
                                0,
                                0,
                                100,
                                22,
                                hostHwnd_,
                                reinterpret_cast<HMENU>(static_cast<UINT_PTR>(kCtrlIdInput)),
                                instance_,
                                nullptr);
    if (editHwnd_ == nullptr) {
        return false;
    }

    SendMessageW(editHwnd_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxDailyInputChars), 0);
    SetWindowLongPtrW(editHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    origEditProc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(editHwnd_,
                          GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(&DailyScheduleView::EditSubclassProc)));
    return true;
}

void DailyScheduleView::Shutdown() noexcept {
    StopScrollTimer();
    EndScrollbarDrag();
    visible_ = false;
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        if (origEditProc_ != nullptr) {
            SetWindowLongPtrW(editHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origEditProc_));
            origEditProc_ = nullptr;
        }
        DestroyWindow(editHwnd_);
    }
    editHwnd_     = nullptr;
    editVisible_  = false;
    lastEditRect_ = {0, 0, 0, 0};
    lastEditFont_ = nullptr;
    DestroyInputBrush();
    DestroyFonts();
    hostHwnd_ = nullptr;
}

DailySchedulePalette DailyScheduleView::GetPaletteForTheme(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        DailySchedulePalette p{};
        p.background    = RGB(246, 247, 249);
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
        p.acceptBg      = RGB(16, 124, 65);
        p.acceptHover   = RGB(24, 152, 82);
        p.dangerHover   = RGB(196, 43, 28);
        p.successBg     = RGB(224, 246, 232);
        p.successBorder = RGB(144, 212, 168);
        p.successText   = RGB(16, 114, 58);
        p.pausedBg      = RGB(236, 238, 242);
        p.pausedText    = RGB(108, 112, 118);
        p.pendingBg     = RGB(252, 244, 222);
        p.pendingBorder = RGB(232, 204, 134);
        p.pendingText   = RGB(146, 98, 16);
        p.barTrack      = RGB(224, 228, 234);
        return p;
    }

    DailySchedulePalette p{};
    p.background    = RGB(32, 32, 34);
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
    p.acceptBg      = RGB(16, 124, 65);
    p.acceptHover   = RGB(24, 152, 82);
    p.dangerHover   = RGB(180, 48, 48);
    p.successBg     = RGB(24, 78, 48);
    p.successBorder = RGB(42, 136, 80);
    p.successText   = RGB(132, 232, 168);
    p.pausedBg      = RGB(58, 58, 64);
    p.pausedText    = RGB(168, 170, 176);
    p.pendingBg     = RGB(64, 56, 36);
    p.pendingBorder = RGB(128, 104, 48);
    p.pendingText   = RGB(240, 204, 112);
    p.barTrack      = RGB(62, 62, 68);
    return p;
}

DailyScheduleLayout DailyScheduleView::ComputeLayout(const RECT&  paneBounds,
                                                     int          dpi,
                                                     DailySubView subView,
                                                     int          inputLines) noexcept {
    DailyScheduleLayout layout{};
    const int           w = paneBounds.right - paneBounds.left;
    const int           h = paneBounds.bottom - paneBounds.top;
    if (w <= 0 || h <= 0) {
        return layout;
    }

    layout.paneRect = paneBounds;
    const int pL    = paneBounds.left;
    const int pR    = std::max<int>(pL + 120, paneBounds.right);
    const int gap   = ScaleByDpi(8, dpi);
    int       y     = paneBounds.top;

    // Row 1: Header title + right-aligned "Refresh Today" button
    const int hdrH     = ScaleByDpi(26, dpi);
    const int refreshW = ScaleByDpi(98, dpi);
    layout.refreshTodayBtn = {pR - refreshW, y, pR, y + hdrH};
    layout.headerRect      = {pL, y, std::max<int>(pL + 60, layout.refreshTodayBtn.left - gap), y + hdrH};
    y += hdrH + gap;

    // Row 2: Segmented sub-view bar [ Scheduled | History ]
    const int segH    = ScaleByDpi(28, dpi);
    const int segGap  = ScaleByDpi(6, dpi);
    const int halfW   = std::max<int>(60, (pR - pL - segGap) / 2);
    layout.subScheduledBtn = {pL, y, pL + halfW, y + segH};
    layout.subHistoryBtn   = {pL + halfW + segGap, y, pR, y + segH};
    y += segH + gap;

    const int bottom = std::max<int>(y + ScaleByDpi(64, dpi), paneBounds.bottom);

    if (subView == DailySubView::Scheduled) {
        const int clampedLines = std::clamp(inputLines, 1, kMaxDailyInputLines);
        const int baseInputH   = ScaleByDpi(32, dpi);
        const int extraLineH   = ScaleByDpi(18, dpi);
        const int inputH       = baseInputH + (clampedLines - 1) * extraLineH;
        const int acceptW      = ScaleByDpi(38, dpi);
        const int inputTop     = std::max<int>(y + ScaleByDpi(48, dpi), bottom - inputH);

        layout.scheduledListRect = {pL, y, pR, std::max<int>(y + ScaleByDpi(40, dpi), inputTop - gap)};
        layout.inputBoxRect      = {pL, inputTop, pR - acceptW - ScaleByDpi(6, dpi), bottom};
        const int editPadX       = ScaleByDpi(8, dpi);
        const int editPadY       = ScaleByDpi(6, dpi);
        layout.inputEditRect     = {layout.inputBoxRect.left + editPadX,
                                    layout.inputBoxRect.top + editPadY,
                                    layout.inputBoxRect.right - editPadX,
                                    layout.inputBoxRect.bottom - editPadY};
        layout.acceptBtn         = {pR - acceptW, bottom - baseInputH, pR, bottom};
    } else {
        // History sub-view: Date navigation bar + 7-day consistency strip + scrollable daily records
        const int navH   = ScaleByDpi(30, dpi);
        const int navBtn = ScaleByDpi(28, dpi);
        const int todayW = ScaleByDpi(54, dpi);
        const int navGap = ScaleByDpi(6, dpi);

        layout.dateNavBarRect = {pL, y, pR, y + navH};
        layout.prevDateBtn    = {pL, y, pL + navBtn, y + navH};
        layout.todayBtn       = {pR - todayW, y, pR, y + navH};
        layout.nextDateBtn    = {layout.todayBtn.left - navGap - navBtn,
                                 y,
                                 layout.todayBtn.left - navGap,
                                 y + navH};
        layout.dateLabelRect  = {layout.prevDateBtn.right + navGap,
                                 y,
                                 std::max<int>(layout.prevDateBtn.right + navGap + 40,
                                               layout.nextDateBtn.left - navGap),
                                 y + navH};
        y += navH + gap;

        const int stripH        = ScaleByDpi(46, dpi);
        layout.summaryStripRect = {pL, y, pR, y + stripH};
        y += stripH + gap;

        layout.historyListRect = {pL, y, pR, std::max<int>(y + ScaleByDpi(44, dpi), bottom)};
    }

    return layout;
}

std::vector<DailyScheduledRowRects> DailyScheduleView::ComputeScheduledRows(
    const RECT&                                     listRect,
    const std::vector<schedule::DailyScheduledTask>& tasks,
    int                                             scrollOffset,
    int                                             dpi,
    int*                                            outTotalHeight) {
    std::vector<DailyScheduledRowRects> rows;
    const int                           listH = listRect.bottom - listRect.top;
    if (tasks.empty() || listH <= 0) {
        if (outTotalHeight != nullptr) {
            *outTotalHeight = 0;
        }
        return rows;
    }

    const int padX     = ScaleByDpi(8, dpi);
    const int padY     = ScaleByDpi(6, dpi);
    const int rowGap   = ScaleByDpi(4, dpi);
    const int scrollW  = ScrollHelper::TrackHitWidthPx(dpi) + ScaleByDpi(2, dpi);
    const int rowRight = std::max<int>(listRect.left + 120, listRect.right - scrollW);
    const int rowW     = rowRight - (listRect.left + 2);

    const int toggleW  = ScaleByDpi(54, dpi);
    const int toggleH  = ScaleByDpi(22, dpi);
    const int delSize  = ScaleByDpi(20, dpi);
    const int badgeW   = (rowW >= ScaleByDpi(430, dpi)) ? ScaleByDpi(96, dpi) : ScaleByDpi(68, dpi);
    const int badgeH   = ScaleByDpi(22, dpi);
    const int gapX     = ScaleByDpi(8, dpi);

    const int toggleLeft = listRect.left + padX;
    const int textLeft   = toggleLeft + toggleW + gapX;
    const int delLeft    = rowRight - delSize - ScaleByDpi(6, dpi);
    const int badgeRight = delLeft - ScaleByDpi(6, dpi);
    const int badgeLeft  = std::max<int>(textLeft + ScaleByDpi(50, dpi), badgeRight - badgeW);
    const int textRight  = std::max<int>(textLeft + ScaleByDpi(40, dpi), badgeLeft - gapX);
    const int textW      = std::max<int>(40, textRight - textLeft);

    std::vector<int> heights;
    heights.reserve(tasks.size());
    int contentH = 0;
    for (size_t i = 0; i < tasks.size(); ++i) {
        const int rh = EstimateWrappedRowHeight(tasks[i].text, textW, dpi);
        heights.push_back(rh);
        contentH += rh;
        if (i + 1 < tasks.size()) {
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
    for (size_t i = 0; i < tasks.size(); ++i) {
        const int rowH      = heights[i];
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH + rowGap;

        if (rowBottom <= listRect.top + 2 || rowTop >= listRect.bottom - 2) {
            continue;
        }

        DailyScheduledRowRects r{};
        r.scheduleId = tasks[i].id;
        r.rowRect    = {listRect.left + 4,
                        std::max<int>(rowTop, listRect.top + 2),
                        rowRight,
                        std::min<int>(rowBottom, listRect.bottom - 2)};
        const int cy = rowTop + ScaleByDpi(20, dpi);
        r.toggleBtn  = {toggleLeft, cy - toggleH / 2, toggleLeft + toggleW, cy - toggleH / 2 + toggleH};
        r.textRect   = {textLeft, rowTop + ScaleByDpi(9, dpi), textRight, rowBottom - ScaleByDpi(9, dpi)};
        r.badgeRect  = {badgeLeft, cy - badgeH / 2, badgeRight, cy - badgeH / 2 + badgeH};
        r.deleteBtn  = {delLeft, cy - delSize / 2, delLeft + delSize, cy - delSize / 2 + delSize};
        rows.push_back(r);
    }

    return rows;
}

std::vector<DailyHistoryRowRects> DailyScheduleView::ComputeHistoryRows(
    const RECT&                                   listRect,
    const std::vector<schedule::DailyTaskRecord>& records,
    int                                           scrollOffset,
    int                                           dpi,
    int*                                          outTotalHeight) {
    std::vector<DailyHistoryRowRects> rows;
    const int                         listH = listRect.bottom - listRect.top;
    if (records.empty() || listH <= 0) {
        if (outTotalHeight != nullptr) {
            *outTotalHeight = 0;
        }
        return rows;
    }

    const int padX     = ScaleByDpi(10, dpi);
    const int padY     = ScaleByDpi(6, dpi);
    const int rowGap   = ScaleByDpi(4, dpi);
    const int scrollW  = ScrollHelper::TrackHitWidthPx(dpi) + ScaleByDpi(2, dpi);
    const int rowRight = std::max<int>(listRect.left + 120, listRect.right - scrollW);

    const int badgeW    = ScaleByDpi(104, dpi);
    const int badgeH    = ScaleByDpi(22, dpi);
    const int textLeft  = listRect.left + padX;
    const int badgeRight = rowRight - ScaleByDpi(8, dpi);
    const int badgeLeft = std::max<int>(textLeft + ScaleByDpi(50, dpi), badgeRight - badgeW);
    const int textRight = std::max<int>(textLeft + ScaleByDpi(40, dpi), badgeLeft - ScaleByDpi(8, dpi));
    const int textW     = std::max<int>(40, textRight - textLeft);

    std::vector<int> heights;
    heights.reserve(records.size());
    int contentH = 0;
    for (size_t i = 0; i < records.size(); ++i) {
        const int rh = EstimateWrappedRowHeight(records[i].taskText, textW, dpi);
        heights.push_back(rh);
        contentH += rh;
        if (i + 1 < records.size()) {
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
    for (size_t i = 0; i < records.size(); ++i) {
        const int rowH      = heights[i];
        const int rowTop    = y;
        const int rowBottom = y + rowH;
        y += rowH + rowGap;

        if (rowBottom <= listRect.top + 2 || rowTop >= listRect.bottom - 2) {
            continue;
        }

        DailyHistoryRowRects r{};
        r.scheduleId  = records[i].scheduleId;
        r.recordIndex = i;
        r.rowRect     = {listRect.left + 4,
                         std::max<int>(rowTop, listRect.top + 2),
                         rowRight,
                         std::min<int>(rowBottom, listRect.bottom - 2)};
        const int cy  = rowTop + ScaleByDpi(20, dpi);
        r.textRect    = {textLeft, rowTop + ScaleByDpi(9, dpi), textRight, rowBottom - ScaleByDpi(9, dpi)};
        r.statusBadge = {badgeLeft, cy - badgeH / 2, badgeRight, cy - badgeH / 2 + badgeH};
        rows.push_back(r);
    }

    return rows;
}

std::vector<DailySummaryPillRects> DailyScheduleView::ComputeSummaryPills(
    const RECT&                                   stripRect,
    const std::vector<schedule::DailyDaySummary>& summariesNewestFirst,
    int                                           dpi) {
    std::vector<DailySummaryPillRects> pills;
    const int                          stripW = stripRect.right - stripRect.left;
    const int                          stripH = stripRect.bottom - stripRect.top;
    if (summariesNewestFirst.empty() || stripW <= 0 || stripH <= 0) {
        return pills;
    }

    const size_t count = std::min<size_t>(summariesNewestFirst.size(), 7);
    const int    gap   = ScaleByDpi(5, dpi);
    const int    totalGaps = static_cast<int>(count > 0 ? count - 1 : 0) * gap;
    const int    pillW = std::max<int>(ScaleByDpi(38, dpi),
                                       (stripW - totalGaps) / static_cast<int>(count));

    pills.reserve(count);
    int x = stripRect.left;
    // Display chronologically oldest (left) -> newest/today (right)
    for (size_t rev = 0; rev < count; ++rev) {
        const size_t idx   = count - 1 - rev;
        const int    right = (rev + 1 == count)
                                 ? stripRect.right
                                 : std::min<int>(stripRect.right, x + pillW);
        DailySummaryPillRects p{};
        p.summaryIndex = idx;
        p.pillRect     = {x, stripRect.top, right, stripRect.bottom};
        pills.push_back(p);
        x = right + gap;
    }
    return pills;
}

DailyViewHitResult DailyScheduleView::HitTest(
    int                                        x,
    int                                        y,
    DailySubView                               subView,
    bool                                       visible,
    const DailyScheduleLayout&                 layout,
    const std::vector<DailyScheduledRowRects>& scheduledRows,
    const std::vector<DailySummaryPillRects>&  summaryPills,
    bool                                       canGoPrevDate,
    bool                                       canGoNextDate) noexcept {
    if (!visible) {
        return {};
    }

    if (PointInRect(x, y, layout.refreshTodayBtn)) {
        return {DailyViewAction::RefreshToday, 0, 0};
    }
    if (PointInRect(x, y, layout.subScheduledBtn)) {
        return {DailyViewAction::ShowScheduled, 0, 0};
    }
    if (PointInRect(x, y, layout.subHistoryBtn)) {
        return {DailyViewAction::ShowHistory, 0, 0};
    }

    if (subView == DailySubView::Scheduled) {
        if (PointInRect(x, y, layout.acceptBtn)) {
            return {DailyViewAction::AddScheduledTask, 0, 0};
        }
        if (PointInRect(x, y, layout.scheduledListRect)) {
            for (const auto& row : scheduledRows) {
                if (PointInRect(x, y, row.deleteBtn)) {
                    return {DailyViewAction::DeleteScheduledTask, row.scheduleId, 0};
                }
                if (PointInRect(x, y, row.toggleBtn)) {
                    return {DailyViewAction::ToggleScheduledTask, row.scheduleId, 0};
                }
                if (PointInRect(x, y, row.rowRect)) {
                    return {DailyViewAction::HoverScheduledRow, row.scheduleId, 0};
                }
            }
        }
        return {};
    }

    // History sub-view
    if (canGoPrevDate && PointInRect(x, y, layout.prevDateBtn)) {
        return {DailyViewAction::PrevDate, 0, 0};
    }
    if (canGoNextDate && PointInRect(x, y, layout.nextDateBtn)) {
        return {DailyViewAction::NextDate, 0, 0};
    }
    if (PointInRect(x, y, layout.todayBtn)) {
        return {DailyViewAction::SelectToday, 0, 0};
    }
    for (const auto& pill : summaryPills) {
        if (PointInRect(x, y, pill.pillRect)) {
            return {DailyViewAction::SelectSummaryDate, 0, pill.summaryIndex};
        }
    }
    return {};
}

bool DailyScheduleView::EnsureFonts(int dpi) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    if (fontDpi_ == effectiveDpi && titleFont_ != nullptr) {
        return true;
    }
    DestroyFonts();
    titleFont_ = CreateUiFont(11, effectiveDpi, FW_SEMIBOLD);
    labelFont_ = CreateUiFont(9, effectiveDpi, FW_SEMIBOLD);
    smallFont_ = CreateUiFont(9, effectiveDpi, FW_NORMAL);
    tinyFont_  = CreateUiFont(8, effectiveDpi, FW_NORMAL);
    fontDpi_   = effectiveDpi;
    return titleFont_ != nullptr && labelFont_ != nullptr;
}

void DailyScheduleView::DestroyFonts() noexcept {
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
    fontDpi_      = 0;
    lastEditFont_ = nullptr;
}

void DailyScheduleView::EnsureInputBrush(COLORREF bgColor) {
    if (inputBrush_ != nullptr && inputBrushColor_ == bgColor) {
        return;
    }
    DestroyInputBrush();
    inputBrush_      = CreateSolidBrush(bgColor);
    inputBrushColor_ = bgColor;
}

void DailyScheduleView::DestroyInputBrush() noexcept {
    if (inputBrush_ != nullptr) {
        DeleteObject(inputBrush_);
        inputBrush_      = nullptr;
        inputBrushColor_ = CLR_INVALID;
    }
}

RECT DailyScheduleView::ComputeActiveListViewport(int dpi) const noexcept {
    const RECT& base = (viewModel_.subView == DailySubView::Scheduled)
                           ? layout_.scheduledListRect
                           : layout_.historyListRect;
    const int   pad  = ScaleByDpi(4, dpi);
    return RECT{base.left + 2,
                base.top + pad,
                base.right - ScaleByDpi(2, dpi),
                std::max<int>(base.top + pad + 1, base.bottom - pad)};
}

void DailyScheduleView::UpdateView(const DailyScheduleViewModel& viewModel,
                                   const RECT&                   paneBounds,
                                   bool                          visible) {
    const bool subViewChanged = (viewModel.subView != viewModel_.subView);
    const bool dateChanged    = (viewModel.selectedDateYmd != viewModel_.selectedDateYmd);
    const auto prevHover      = viewModel_.hovered;

    if (subViewChanged || dateChanged || !visible) {
        StopScrollTimer();
        EndScrollbarDrag();
        if (subViewChanged || dateChanged) {
            listScroll_ = {};
        }
    }

    viewModel_                   = viewModel;
    viewModel_.hovered           = (visible && !subViewChanged) ? prevHover : DailyViewHitResult{};
    viewModel_.inputLines        = inputLines_;
    viewModel_.listScroll        = listScroll_.offset;
    viewModel_.scrollbarHovered  = listScroll_.hovered;
    viewModel_.scrollbarDragging = listScroll_.dragging;
    paneBounds_                  = paneBounds;
    visible_                     = visible;

    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);
    RecalculateLayout();
    SyncChildControls();
}

void DailyScheduleView::FocusInput() const {
    if (visible_ && viewModel_.subView == DailySubView::Scheduled &&
        editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        SetFocus(editHwnd_);
    }
}

void DailyScheduleView::ClearInput() {
    if (editHwnd_ != nullptr && IsWindow(editHwnd_)) {
        SetWindowTextW(editHwnd_, L"");
        SyncInputLines();
    }
}

int DailyScheduleView::ListScroll() const noexcept {
    return listScroll_.offset;
}

bool DailyScheduleView::ScrollbarHovered() const noexcept {
    return listScroll_.hovered;
}

bool DailyScheduleView::ScrollbarDragging() const noexcept {
    return listScroll_.dragging;
}

int DailyScheduleView::InputLines() const noexcept {
    return inputLines_;
}

const DailyViewHitResult& DailyScheduleView::Hovered() const noexcept {
    return viewModel_.hovered;
}

void DailyScheduleView::RecalculateLayout() {
    const int dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    layout_       = ComputeLayout(paneBounds_, dpi, viewModel_.subView, inputLines_);

    const RECT vp  = ComputeActiveListViewport(dpi);
    const int  vpH = std::max<int>(1, vp.bottom - vp.top);

    if (viewModel_.subView == DailySubView::Scheduled) {
        historyRows_.clear();
        summaryPills_.clear();
        if (viewModel_.scheduledTasks != nullptr) {
            scheduledRows_ = ComputeScheduledRows(layout_.scheduledListRect,
                                                  *viewModel_.scheduledTasks,
                                                  listScroll_.offset,
                                                  dpi,
                                                  &listTotalHeight_);
            ScrollHelper::ClampState(listScroll_, vpH, listTotalHeight_);
            if (viewModel_.listScroll != listScroll_.offset) {
                viewModel_.listScroll = listScroll_.offset;
                scheduledRows_        = ComputeScheduledRows(layout_.scheduledListRect,
                                                             *viewModel_.scheduledTasks,
                                                             listScroll_.offset,
                                                             dpi,
                                                             &listTotalHeight_);
            }
        } else {
            scheduledRows_.clear();
            listTotalHeight_ = 0;
        }
    } else {
        scheduledRows_.clear();
        if (viewModel_.recentSummaries != nullptr) {
            summaryPills_ =
                ComputeSummaryPills(layout_.summaryStripRect, *viewModel_.recentSummaries, dpi);
        } else {
            summaryPills_.clear();
        }
        if (viewModel_.historyRecords != nullptr) {
            historyRows_ = ComputeHistoryRows(layout_.historyListRect,
                                              *viewModel_.historyRecords,
                                              listScroll_.offset,
                                              dpi,
                                              &listTotalHeight_);
            ScrollHelper::ClampState(listScroll_, vpH, listTotalHeight_);
            if (viewModel_.listScroll != listScroll_.offset) {
                viewModel_.listScroll = listScroll_.offset;
                historyRows_          = ComputeHistoryRows(layout_.historyListRect,
                                                           *viewModel_.historyRecords,
                                                           listScroll_.offset,
                                                           dpi,
                                                           &listTotalHeight_);
            }
        } else {
            historyRows_.clear();
            listTotalHeight_ = 0;
        }
    }

    listScrollbar_ = ScrollHelper::ComputeMetrics(
        vp, listTotalHeight_, listScroll_.offset, dpi, listScroll_.hovered || listScroll_.dragging);
    viewModel_.listScroll        = listScroll_.offset;
    viewModel_.scrollbarHovered  = listScroll_.hovered;
    viewModel_.scrollbarDragging = listScroll_.dragging;
}

void DailyScheduleView::SyncChildControls() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }
    const bool shouldShow = (visible_ && viewModel_.subView == DailySubView::Scheduled);
    if (!shouldShow) {
        if (editVisible_) {
            ShowWindow(editHwnd_, SW_HIDE);
            editVisible_ = false;
        }
        return;
    }

    if (smallFont_ != nullptr && lastEditFont_ != smallFont_) {
        SendMessageW(editHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(smallFont_), TRUE);
        lastEditFont_ = smallFont_;
    }
    if (!RectsEqual(lastEditRect_, layout_.inputEditRect)) {
        SetWindowPos(editHwnd_,
                     nullptr,
                     layout_.inputEditRect.left,
                     layout_.inputEditRect.top,
                     std::max<int>(20, layout_.inputEditRect.right - layout_.inputEditRect.left),
                     std::max<int>(18, layout_.inputEditRect.bottom - layout_.inputEditRect.top),
                     SWP_NOZORDER | SWP_NOACTIVATE);
        lastEditRect_ = layout_.inputEditRect;
    }
    if (!editVisible_) {
        ShowWindow(editHwnd_, SW_SHOW);
        editVisible_ = true;
    }
}

void DailyScheduleView::SyncInputLines() {
    if (editHwnd_ == nullptr || !IsWindow(editHwnd_)) {
        return;
    }
    const int lines = std::clamp<int>(
        static_cast<int>(SendMessageW(editHwnd_, EM_GETLINECOUNT, 0, 0)), 1, kMaxDailyInputLines);
    if (lines != inputLines_) {
        inputLines_           = lines;
        viewModel_.inputLines = inputLines_;
        if (visible_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            RecalculateLayout();
            SyncChildControls();
            InvalidateRect(hostHwnd_, nullptr, FALSE);
        }
    }
}

void DailyScheduleView::CommitInput() {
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

    if (!HasNonWhitespace(buf)) {
        SetWindowTextW(editHwnd_, L"");
        SyncInputLines();
        return;
    }

    SetWindowTextW(editHwnd_, L"");
    SyncInputLines();
    if (onAddTask_) {
        onAddTask_(buf);
    }
    if (visible_ && viewModel_.subView == DailySubView::Scheduled) {
        SetFocus(editHwnd_);
    }
}

void DailyScheduleView::StartScrollTimer() {
    if (!scrollTimerActive_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        if (SetTimer(hostHwnd_, kTimerScroll, ScrollHelper::kSmoothScrollIntervalMs, nullptr) != 0) {
            scrollTimerActive_ = true;
        }
    }
}

void DailyScheduleView::StopScrollTimer() noexcept {
    if (scrollTimerActive_ && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        KillTimer(hostHwnd_, kTimerScroll);
    }
    scrollTimerActive_ = false;
}

void DailyScheduleView::EndScrollbarDrag() noexcept {
    if (!listScroll_.dragging) {
        return;
    }
    ScrollHelper::EndDrag(listScroll_);
    viewModel_.scrollbarDragging = false;
    if (hostHwnd_ != nullptr && GetCapture() == hostHwnd_) {
        ReleaseCapture();
    }
    if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        RecalculateLayout();
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

bool DailyScheduleView::HandleCommand(WPARAM wParam, LPARAM /*lParam*/) {
    const UINT ctrlId = LOWORD(wParam);
    const UINT code   = HIWORD(wParam);
    if (ctrlId != kCtrlIdInput) {
        return false;
    }
    if (code == EN_CHANGE) {
        SyncInputLines();
        return true;
    }
    if (code == kNotifyCommitInput) {
        CommitInput();
        return true;
    }
    return false;
}

bool DailyScheduleView::HandleTimer(WPARAM timerId) {
    if (timerId != kTimerScroll) {
        return false;
    }
    const int  dpi       = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const RECT vp        = ComputeActiveListViewport(dpi);
    const int  vpH       = std::max<int>(1, vp.bottom - vp.top);
    bool       changed   = false;
    const bool keepGoing = ScrollHelper::StepAnimation(listScroll_, vpH, listTotalHeight_, &changed);
    if (!keepGoing) {
        StopScrollTimer();
    }
    if (changed) {
        viewModel_.listScroll = listScroll_.offset;
        RecalculateLayout();
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
            UpdateWindow(hostHwnd_);
        }
    }
    return true;
}

bool DailyScheduleView::HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush) {
    if (editHwnd == nullptr || editHwnd != editHwnd_) {
        return false;
    }
    const DailySchedulePalette pal = GetPaletteForTheme(viewModel_.systemTheme);
    EnsureInputBrush(pal.inputBg);
    SetTextColor(dc, pal.textPrimary);
    SetBkColor(dc, pal.inputBg);
    outBrush = inputBrush_;
    return true;
}

bool DailyScheduleView::HandleLButtonDown(int x, int y) {
    if (!visible_) {
        return false;
    }
    if (ScrollHelper::BeginDrag(listScroll_, x, y, listScrollbar_)) {
        StopScrollTimer();
        viewModel_.listScroll        = listScroll_.offset;
        viewModel_.scrollbarHovered  = true;
        viewModel_.scrollbarDragging = true;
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

bool DailyScheduleView::HandleMouseMove(int x, int y, WPARAM wParam) {
    if (!visible_) {
        return false;
    }
    if (listScroll_.dragging) {
        if (wParam != 0 && (wParam & MK_LBUTTON) == 0) {
            EndScrollbarDrag();
        } else if (ScrollHelper::UpdateDrag(listScroll_, y, listScrollbar_)) {
            viewModel_.listScroll = listScroll_.offset;
            RecalculateLayout();
            if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
                InvalidateRect(hostHwnd_, nullptr, FALSE);
                UpdateWindow(hostHwnd_);
            }
        }
        return true;
    }

    const bool nextSbHover = (ScrollHelper::HitTest(x, y, listScrollbar_) != ScrollbarHit::None);
    const DailyViewHitResult nextHit =
        nextSbHover
            ? DailyViewHitResult{}
            : HitTest(x,
                      y,
                      viewModel_.subView,
                      visible_,
                      layout_,
                      scheduledRows_,
                      summaryPills_,
                      viewModel_.canGoPrevDate,
                      viewModel_.canGoNextDate);

    const bool sbChanged = (nextSbHover != listScroll_.hovered);
    const bool hitChanged =
        (nextHit.action != viewModel_.hovered.action ||
         nextHit.itemId != viewModel_.hovered.itemId ||
         nextHit.summaryIndex != viewModel_.hovered.summaryIndex);

    if (sbChanged || hitChanged) {
        listScroll_.hovered         = nextSbHover;
        viewModel_.scrollbarHovered = nextSbHover;
        viewModel_.hovered          = nextHit;
        if (sbChanged) {
            RecalculateLayout();
        }
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

void DailyScheduleView::HandleMouseLeave() {
    if (!visible_) {
        return;
    }
    bool changed = false;
    if (viewModel_.hovered.action != DailyViewAction::None) {
        viewModel_.hovered = {};
        changed            = true;
    }
    if (!listScroll_.dragging && listScroll_.hovered) {
        listScroll_.hovered         = false;
        viewModel_.scrollbarHovered = false;
        RecalculateLayout();
        changed = true;
    }
    if (changed && hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
        InvalidateRect(hostHwnd_, nullptr, FALSE);
    }
}

bool DailyScheduleView::HandleMouseWheel(int x, int y, int rawWheelDelta) {
    if (!visible_ || rawWheelDelta == 0 || listScroll_.dragging) {
        return false;
    }
    const RECT& listRc = (viewModel_.subView == DailySubView::Scheduled)
                             ? layout_.scheduledListRect
                             : layout_.historyListRect;
    if (!PointInRect(x, y, listRc)) {
        return false;
    }

    const int               dpi = (viewModel_.dpiScale > 0) ? viewModel_.dpiScale : constants::kBaseDpi;
    const RECT              vp  = ComputeActiveListViewport(dpi);
    const int               vpH = std::max<int>(1, vp.bottom - vp.top);
    const ScrollWheelResult res =
        ScrollHelper::ApplyWheelDelta(listScroll_, rawWheelDelta, vpH, listTotalHeight_, dpi);
    viewModel_.listScroll = listScroll_.offset;

    if (res.needAnimation) {
        StartScrollTimer();
    } else if (std::abs(rawWheelDelta) < WHEEL_DELTA) {
        StopScrollTimer();
    }
    if (res.changed) {
        RecalculateLayout();
        if (hostHwnd_ != nullptr && IsWindow(hostHwnd_)) {
            InvalidateRect(hostHwnd_, nullptr, FALSE);
            UpdateWindow(hostHwnd_);
        }
    }
    return true;
}

bool DailyScheduleView::HandleLButtonUp(int x, int y) {
    if (!visible_) {
        return false;
    }
    if (listScroll_.dragging) {
        EndScrollbarDrag();
        return true;
    }

    const DailyViewHitResult hit = HitTest(x,
                                           y,
                                           viewModel_.subView,
                                           visible_,
                                           layout_,
                                           scheduledRows_,
                                           summaryPills_,
                                           viewModel_.canGoPrevDate,
                                           viewModel_.canGoNextDate);
    if (hit.action == DailyViewAction::None || hit.action == DailyViewAction::HoverScheduledRow) {
        return false;
    }
    if (hit.action == DailyViewAction::AddScheduledTask) {
        CommitInput();
        return true;
    }

    std::wstring dateArg;
    if (hit.action == DailyViewAction::SelectSummaryDate &&
        viewModel_.recentSummaries != nullptr &&
        hit.summaryIndex < viewModel_.recentSummaries->size()) {
        dateArg = (*viewModel_.recentSummaries)[hit.summaryIndex].date;
    }
    if (onAction_) {
        onAction_(hit.action, hit.itemId, dateArg);
    }
    return true;
}

void DailyScheduleView::HandleCaptureLost() {
    EndScrollbarDrag();
}

LRESULT CALLBACK DailyScheduleView::EditSubclassProc(HWND   hwnd,
                                                     UINT   msg,
                                                     WPARAM wParam,
                                                     LPARAM lParam) {
    auto* self = reinterpret_cast<DailyScheduleView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr && msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN) {
            const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (shiftDown) {
                SendMessageW(hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"\r\n"));
                self->SyncInputLines();
                return 0;
            }
            if (self->hostHwnd_ != nullptr) {
                PostMessageW(self->hostHwnd_,
                             WM_COMMAND,
                             MAKEWPARAM(kCtrlIdInput, kNotifyCommitInput),
                             reinterpret_cast<LPARAM>(hwnd));
            }
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            SetWindowTextW(hwnd, L"");
            self->SyncInputLines();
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
            const DailySchedulePalette pal = GetPaletteForTheme(self->viewModel_.systemTheme);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, pal.textSecondary);
            HGDIOBJ oldF = (self->smallFont_ != nullptr) ? SelectObject(dc, self->smallFont_) : nullptr;
            DrawTextW(dc,
                      L"Add a daily recurring task... (Enter to add, Shift+Enter for new line)",
                      -1,
                      &rc,
                      DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (oldF != nullptr) {
                SelectObject(dc, oldF);
            }
            ReleaseDC(hwnd, dc);
        }
        return res;
    }
    if (self != nullptr && self->origEditProc_ != nullptr) {
        return CallWindowProcW(self->origEditProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool DailyScheduleView::PaintToDc(HDC                           targetDc,
                                  const RECT&                   paneBounds,
                                  bool                          visible,
                                  const DailyScheduleViewModel& viewModel) {
    if (targetDc == nullptr || !visible || paneBounds.right <= paneBounds.left ||
        paneBounds.bottom <= paneBounds.top) {
        return false;
    }

    const int dpi = (viewModel.dpiScale > 0) ? viewModel.dpiScale : constants::kBaseDpi;
    EnsureFonts(dpi);

    const DailySchedulePalette pal        = GetPaletteForTheme(viewModel.systemTheme);
    const DailyScheduleLayout  layout     = ComputeLayout(paneBounds, dpi, viewModel.subView, viewModel.inputLines);
    const int                  btnRadius  = ScaleByDpi(6, dpi);
    const int                  cardRadius = ScaleByDpi(8, dpi);
    const int                  pillRadius = ScaleByDpi(10, dpi);

    HGDIOBJ oldFont = SelectObject(targetDc, titleFont_);
    SetBkMode(targetDc, TRANSPARENT);

    auto drawBtn = [&](const RECT&     r,
                       const wchar_t*  text,
                       bool            active,
                       bool            hovered,
                       bool            enabled = true,
                       bool            accept  = false) {
        if (r.right <= r.left || r.bottom <= r.top) {
            return;
        }
        COLORREF fill   = pal.buttonBg;
        COLORREF border = pal.cardBorder;
        COLORREF fg     = enabled ? pal.textPrimary : pal.textSecondary;
        if (accept) {
            fill   = hovered ? pal.acceptHover : pal.acceptBg;
            border = fill;
            fg     = RGB(255, 255, 255);
        } else if (active) {
            fill   = pal.buttonActive;
            border = pal.buttonActive;
            fg     = pal.activeText;
        } else if (enabled && hovered) {
            fill = pal.buttonHover;
        }
        DrawRoundedBox(targetDc, r, btnRadius, fill, border);
        SelectObject(targetDc, labelFont_);
        SetTextColor(targetDc, fg);
        RECT tr = r;
        DrawTextW(targetDc, text, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };

    // Row 1: Header title + Refresh Today button
    SetTextColor(targetDc, pal.textPrimary);
    RECT hdrRc = layout.headerRect;
    DrawTextW(targetDc, L"Daily Scheduler", -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    drawBtn(layout.refreshTodayBtn,
            L"\x21BB Refresh Today",
            false,
            viewModel.hovered.action == DailyViewAction::RefreshToday);

    // Row 2: Segmented sub-view switch [ Scheduled (N) | History ]
    const size_t       activeCount = (viewModel.scheduledTasks != nullptr) ? viewModel.scheduledTasks->size() : 0;
    const std::wstring schedLabel  = L"Scheduled (" + std::to_wstring(activeCount) + L")";
    drawBtn(layout.subScheduledBtn,
            schedLabel.c_str(),
            viewModel.subView == DailySubView::Scheduled,
            viewModel.hovered.action == DailyViewAction::ShowScheduled);
    drawBtn(layout.subHistoryBtn,
            L"History",
            viewModel.subView == DailySubView::History,
            viewModel.hovered.action == DailyViewAction::ShowHistory);

    if (viewModel.subView == DailySubView::Scheduled) {
        // Bottom input box + accept button
        DrawRoundedBox(targetDc, layout.inputBoxRect, btnRadius, pal.inputBg, pal.accent);
        drawBtn(layout.acceptBtn,
                L"\x2713",
                false,
                viewModel.hovered.action == DailyViewAction::AddScheduledTask,
                true,
                true);

        // Scrollable Scheduled tasks card
        DrawRoundedBox(targetDc, layout.scheduledListRect, cardRadius, pal.cardBg, pal.cardBorder);

        if (viewModel.scheduledTasks == nullptr || viewModel.scheduledTasks->empty()) {
            SelectObject(targetDc, smallFont_);
            SetTextColor(targetDc, pal.textSecondary);
            RECT emptyRc = layout.scheduledListRect;
            emptyRc.left += ScaleByDpi(16, dpi);
            emptyRc.right -= ScaleByDpi(16, dpi);
            emptyRc.top += ScaleByDpi(28, dpi);
            DrawTextW(targetDc,
                      L"No daily recurring tasks yet.\nAdd a task below to auto-refresh it into Tasks every day and track completion history.",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_WORDBREAK);
        } else {
            const int savedDc = SaveDC(targetDc);
            IntersectClipRect(targetDc,
                              layout.scheduledListRect.left + 1,
                              layout.scheduledListRect.top + 1,
                              layout.scheduledListRect.right - 1,
                              layout.scheduledListRect.bottom - 1);

            int        totalH = 0;
            const auto rows   = ComputeScheduledRows(layout.scheduledListRect,
                                                     *viewModel.scheduledTasks,
                                                     viewModel.listScroll,
                                                     dpi,
                                                     &totalH);

            for (const auto& row : rows) {
                size_t                              taskIdx = 0;
                const schedule::DailyScheduledTask* taskPtr = nullptr;
                for (size_t i = 0; i < viewModel.scheduledTasks->size(); ++i) {
                    if ((*viewModel.scheduledTasks)[i].id == row.scheduleId) {
                        taskPtr = &(*viewModel.scheduledTasks)[i];
                        taskIdx = i;
                        break;
                    }
                }
                if (taskPtr == nullptr) {
                    continue;
                }

                const bool rowHovered =
                    ((viewModel.hovered.action == DailyViewAction::HoverScheduledRow ||
                      viewModel.hovered.action == DailyViewAction::ToggleScheduledTask ||
                      viewModel.hovered.action == DailyViewAction::DeleteScheduledTask) &&
                     viewModel.hovered.itemId == row.scheduleId);
                if (rowHovered) {
                    DrawRoundedBox(targetDc, row.rowRect, btnRadius, pal.buttonHover, pal.buttonHover);
                }

                // Active / Paused toggle pill
                const bool toggleHovered =
                    (viewModel.hovered.action == DailyViewAction::ToggleScheduledTask &&
                     viewModel.hovered.itemId == row.scheduleId);
                const COLORREF togFill   = taskPtr->enabled
                                               ? (toggleHovered ? pal.acceptHover : pal.successBg)
                                               : (toggleHovered ? pal.buttonHover : pal.pausedBg);
                const COLORREF togBorder = taskPtr->enabled ? pal.successBorder : pal.cardBorder;
                const COLORREF togFg     = taskPtr->enabled
                                               ? (toggleHovered ? RGB(255, 255, 255) : pal.successText)
                                               : pal.pausedText;
                DrawRoundedBox(targetDc, row.toggleBtn, pillRadius, togFill, togBorder);
                SelectObject(targetDc, tinyFont_);
                SetTextColor(targetDc, togFg);
                RECT togRc = row.toggleBtn;
                DrawTextW(targetDc,
                          taskPtr->enabled ? L"Active" : L"Paused",
                          -1,
                          &togRc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                // Multi-line task text
                SelectObject(targetDc, smallFont_);
                SetTextColor(targetDc, taskPtr->enabled ? pal.textPrimary : pal.textSecondary);
                RECT txtRc = row.textRect;
                DrawTextW(targetDc,
                          taskPtr->text.c_str(),
                          -1,
                          &txtRc,
                          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

                // Today's status & historical completion ratio badge
                schedule::DailyTaskStats st{};
                if (viewModel.scheduledStats != nullptr &&
                    taskIdx < viewModel.scheduledStats->size()) {
                    st = (*viewModel.scheduledStats)[taskIdx];
                }
                const bool wideBadge = (row.badgeRect.right - row.badgeRect.left) >= ScaleByDpi(88, dpi);
                std::wstring badgeLabel;
                COLORREF     badgeFill   = pal.pausedBg;
                COLORREF     badgeBorder = pal.cardBorder;
                COLORREF     badgeText   = pal.textSecondary;

                if (st.hasRecordToday && st.completedToday) {
                    badgeFill   = pal.successBg;
                    badgeBorder = pal.successBorder;
                    badgeText   = pal.successText;
                    badgeLabel  = wideBadge
                                      ? (L"\x2713 Done \x00B7 " + std::to_wstring(st.completedDays) +
                                         L"/" + std::to_wstring(st.totalDays))
                                      : (L"\x2713 " + std::to_wstring(st.completedDays) + L"/" +
                                         std::to_wstring(st.totalDays));
                } else if (st.hasRecordToday) {
                    badgeFill   = pal.pendingBg;
                    badgeBorder = pal.pendingBorder;
                    badgeText   = pal.pendingText;
                    badgeLabel  = wideBadge
                                      ? (L"\x25CB Today \x00B7 " + std::to_wstring(st.completedDays) +
                                         L"/" + std::to_wstring(st.totalDays))
                                      : (L"\x25CB " + std::to_wstring(st.completedDays) + L"/" +
                                         std::to_wstring(st.totalDays));
                } else if (st.totalDays > 0) {
                    badgeLabel = std::to_wstring(st.completedDays) + L"/" +
                                 std::to_wstring(st.totalDays) + L"d";
                } else {
                    badgeLabel = taskPtr->enabled ? L"Scheduled" : L"Paused";
                }

                DrawRoundedBox(targetDc, row.badgeRect, pillRadius, badgeFill, badgeBorder);
                SelectObject(targetDc, tinyFont_);
                SetTextColor(targetDc, badgeText);
                RECT bdRc = row.badgeRect;
                DrawTextW(targetDc,
                          badgeLabel.c_str(),
                          -1,
                          &bdRc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

                // Hover delete button
                if (rowHovered) {
                    const bool delHover =
                        (viewModel.hovered.action == DailyViewAction::DeleteScheduledTask &&
                         viewModel.hovered.itemId == row.scheduleId);
                    DrawRoundedBox(targetDc,
                                   row.deleteBtn,
                                   ScaleByDpi(4, dpi),
                                   delHover ? pal.dangerHover : pal.buttonBg,
                                   delHover ? pal.dangerHover : pal.cardBorder);
                    SelectObject(targetDc, labelFont_);
                    SetTextColor(targetDc, delHover ? RGB(255, 255, 255) : pal.textSecondary);
                    RECT delRc = row.deleteBtn;
                    DrawTextW(targetDc, L"\x00D7", -1, &delRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                }
            }

            const int  padY = ScaleByDpi(4, dpi);
            const RECT vp   = {layout.scheduledListRect.left + 2,
                               layout.scheduledListRect.top + padY,
                               layout.scheduledListRect.right - ScaleByDpi(2, dpi),
                               std::max<int>(layout.scheduledListRect.top + padY + 1,
                                             layout.scheduledListRect.bottom - padY)};
            const bool exp  = viewModel.scrollbarHovered || viewModel.scrollbarDragging;
            const ScrollbarMetrics sb =
                ScrollHelper::ComputeMetrics(vp, totalH, viewModel.listScroll, dpi, exp);
            ScrollHelper::PaintScrollbar(targetDc,
                                         sb,
                                         pal.buttonBg,
                                         pal.textSecondary,
                                         pal.accent,
                                         exp,
                                         viewModel.scrollbarDragging);

            RestoreDC(targetDc, savedDc);
        }
    } else {
        // History sub-view
        drawBtn(layout.prevDateBtn,
                L"\x2039",
                false,
                viewModel.hovered.action == DailyViewAction::PrevDate,
                viewModel.canGoPrevDate);
        drawBtn(layout.nextDateBtn,
                L"\x203A",
                false,
                viewModel.hovered.action == DailyViewAction::NextDate,
                viewModel.canGoNextDate);
        const bool isTodaySelected =
            (!viewModel.todayYmd.empty() && viewModel.selectedDateYmd == viewModel.todayYmd);
        drawBtn(layout.todayBtn,
                L"Today",
                isTodaySelected,
                viewModel.hovered.action == DailyViewAction::SelectToday);

        // Center date label + completion ratio pill
        DrawRoundedBox(targetDc, layout.dateLabelRect, btnRadius, pal.cardBg, pal.cardBorder);
        size_t doneCount  = 0;
        size_t totalCount = 0;
        if (viewModel.historyRecords != nullptr) {
            totalCount = viewModel.historyRecords->size();
            for (const auto& rec : *viewModel.historyRecords) {
                if (rec.completed) {
                    ++doneCount;
                }
            }
        }
        const std::wstring activeDate =
            viewModel.selectedDateYmd.empty() ? viewModel.todayYmd : viewModel.selectedDateYmd;
        std::wstring dateHeading =
            schedule::DailyScheduler::FormatFriendlyDateLabel(activeDate, viewModel.todayYmd);
        if (totalCount > 0) {
            const int pct = static_cast<int>((doneCount * 100) / totalCount);
            dateHeading += L"  \x00B7  " + std::to_wstring(doneCount) + L"/" +
                           std::to_wstring(totalCount) + L" (" + std::to_wstring(pct) + L"%)";
        }
        SelectObject(targetDc, labelFont_);
        SetTextColor(targetDc, pal.textPrimary);
        RECT dateRc = layout.dateLabelRect;
        dateRc.left += ScaleByDpi(8, dpi);
        dateRc.right -= ScaleByDpi(8, dpi);
        DrawTextW(targetDc,
                  dateHeading.c_str(),
                  -1,
                  &dateRc,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // 7-day consistency summary strip
        if (viewModel.recentSummaries == nullptr || viewModel.recentSummaries->empty()) {
            DrawRoundedBox(targetDc, layout.summaryStripRect, cardRadius, pal.cardBg, pal.cardBorder);
            SelectObject(targetDc, tinyFont_);
            SetTextColor(targetDc, pal.textSecondary);
            RECT stripEmpty = layout.summaryStripRect;
            DrawTextW(targetDc,
                      L"Daily completion summaries will appear here once scheduled tasks run.",
                      -1,
                      &stripEmpty,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        } else {
            const auto pills =
                ComputeSummaryPills(layout.summaryStripRect, *viewModel.recentSummaries, dpi);
            for (const auto& pill : pills) {
                const auto& sum = (*viewModel.recentSummaries)[pill.summaryIndex];
                const bool  selected = (sum.date == activeDate);
                const bool  hovered =
                    (viewModel.hovered.action == DailyViewAction::SelectSummaryDate &&
                     viewModel.hovered.summaryIndex == pill.summaryIndex);

                const COLORREF pFill   = selected
                                             ? pal.buttonActive
                                             : (hovered ? pal.buttonHover : pal.cardBg);
                const COLORREF pBorder = selected ? pal.buttonActive : pal.cardBorder;
                const COLORREF pText   = selected ? pal.activeText : pal.textPrimary;
                const COLORREF pSub    = selected ? pal.activeText : pal.textSecondary;

                DrawRoundedBox(targetDc, pill.pillRect, btnRadius, pFill, pBorder);

                const int padX = ScaleByDpi(4, dpi);
                const int topH = ScaleByDpi(15, dpi);
                RECT      topR = {pill.pillRect.left + padX,
                                  pill.pillRect.top + ScaleByDpi(4, dpi),
                                  pill.pillRect.right - padX,
                                  pill.pillRect.top + ScaleByDpi(4, dpi) + topH};
                SelectObject(targetDc, tinyFont_);
                SetTextColor(targetDc, pText);
                const std::wstring shortDay = FormatShortDayLabel(sum.date, viewModel.todayYmd);
                DrawTextW(targetDc,
                          shortDay.c_str(),
                          -1,
                          &topR,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

                RECT midR = {pill.pillRect.left + padX,
                             topR.bottom,
                             pill.pillRect.right - padX,
                             topR.bottom + ScaleByDpi(14, dpi)};
                SetTextColor(targetDc, pSub);
                const std::wstring ratio =
                    std::to_wstring(sum.completed) + L"/" + std::to_wstring(sum.total);
                DrawTextW(targetDc,
                          ratio.c_str(),
                          -1,
                          &midR,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);

                // Mini completion progress bar at bottom of pill
                const int barH = std::max(3, ScaleByDpi(4, dpi));
                RECT      barTrackRc = {pill.pillRect.left + ScaleByDpi(6, dpi),
                                        pill.pillRect.bottom - ScaleByDpi(5, dpi) - barH,
                                        pill.pillRect.right - ScaleByDpi(6, dpi),
                                        pill.pillRect.bottom - ScaleByDpi(5, dpi)};
                if (barTrackRc.right > barTrackRc.left) {
                    const COLORREF trackCol = selected ? RGB(40, 140, 224) : pal.barTrack;
                    DrawRoundedBox(targetDc, barTrackRc, barH, trackCol, trackCol);
                    if (sum.total > 0 && sum.completed > 0) {
                        const int fullW = barTrackRc.right - barTrackRc.left;
                        const int fillW = std::clamp<int>(
                            static_cast<int>((static_cast<size_t>(fullW) * sum.completed) / sum.total),
                            barH,
                            fullW);
                        RECT barFillRc = {barTrackRc.left,
                                          barTrackRc.top,
                                          barTrackRc.left + fillW,
                                          barTrackRc.bottom};
                        const bool allDone = (sum.completed >= sum.total);
                        const COLORREF fillCol =
                            selected ? RGB(255, 255, 255)
                                     : (allDone ? pal.acceptHover : pal.accent);
                        DrawRoundedBox(targetDc, barFillRc, barH, fillCol, fillCol);
                    }
                }
            }
        }

        // Scrollable daily completion log card
        DrawRoundedBox(targetDc, layout.historyListRect, cardRadius, pal.cardBg, pal.cardBorder);

        if (viewModel.historyRecords == nullptr || viewModel.historyRecords->empty()) {
            SelectObject(targetDc, smallFont_);
            SetTextColor(targetDc, pal.textSecondary);
            RECT emptyRc = layout.historyListRect;
            emptyRc.left += ScaleByDpi(16, dpi);
            emptyRc.right -= ScaleByDpi(16, dpi);
            emptyRc.top += ScaleByDpi(28, dpi);
            DrawTextW(targetDc,
                      L"No daily task records for this date.\nAdd tasks under Scheduled to begin tracking daily completion history.",
                      -1,
                      &emptyRc,
                      DT_CENTER | DT_WORDBREAK);
        } else {
            const int savedDc = SaveDC(targetDc);
            IntersectClipRect(targetDc,
                              layout.historyListRect.left + 1,
                              layout.historyListRect.top + 1,
                              layout.historyListRect.right - 1,
                              layout.historyListRect.bottom - 1);

            int        totalH = 0;
            const auto rows   = ComputeHistoryRows(layout.historyListRect,
                                                   *viewModel.historyRecords,
                                                   viewModel.listScroll,
                                                   dpi,
                                                   &totalH);

            for (const auto& row : rows) {
                if (row.recordIndex >= viewModel.historyRecords->size()) {
                    continue;
                }
                const auto& rec = (*viewModel.historyRecords)[row.recordIndex];

                SelectObject(targetDc, smallFont_);
                SetTextColor(targetDc, rec.completed ? pal.textPrimary : pal.textSecondary);
                RECT txtRc = row.textRect;
                DrawTextW(targetDc,
                          rec.taskText.c_str(),
                          -1,
                          &txtRc,
                          DT_LEFT | DT_TOP | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

                const COLORREF bFill   = rec.completed ? pal.successBg : pal.pendingBg;
                const COLORREF bBorder = rec.completed ? pal.successBorder : pal.pendingBorder;
                const COLORREF bText   = rec.completed ? pal.successText : pal.pendingText;
                DrawRoundedBox(targetDc, row.statusBadge, pillRadius, bFill, bBorder);
                SelectObject(targetDc, tinyFont_);
                SetTextColor(targetDc, bText);
                RECT stRc = row.statusBadge;
                DrawTextW(targetDc,
                          rec.completed ? L"\x2713 Completed" : L"\x25CB Uncompleted",
                          -1,
                          &stRc,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }

            const int  padY = ScaleByDpi(4, dpi);
            const RECT vp   = {layout.historyListRect.left + 2,
                               layout.historyListRect.top + padY,
                               layout.historyListRect.right - ScaleByDpi(2, dpi),
                               std::max<int>(layout.historyListRect.top + padY + 1,
                                             layout.historyListRect.bottom - padY)};
            const bool exp  = viewModel.scrollbarHovered || viewModel.scrollbarDragging;
            const ScrollbarMetrics sb =
                ScrollHelper::ComputeMetrics(vp, totalH, viewModel.listScroll, dpi, exp);
            ScrollHelper::PaintScrollbar(targetDc,
                                         sb,
                                         pal.buttonBg,
                                         pal.textSecondary,
                                         pal.accent,
                                         exp,
                                         viewModel.scrollbarDragging);

            RestoreDC(targetDc, savedDc);
        }
    }

    SelectObject(targetDc, oldFont);
    return true;
}

} // namespace tasknotes::ui
