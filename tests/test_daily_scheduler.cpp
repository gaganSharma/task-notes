#include "tasknotes/core/Platform.h"
#include "tasknotes/schedule/DailyScheduler.h"

#include <iostream>
#include <string>

namespace {

int gDailySchedFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gDailySchedFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct TempFileGuard {
    std::wstring path;
    ~TempFileGuard() {
        if (!path.empty()) {
            DeleteFileW(path.c_str());
        }
    }
};

std::wstring MakeTempPath(const wchar_t* tag) {
    wchar_t dir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, dir);
    return std::wstring(dir) + L"tasknotes_daily_test_" + std::to_wstring(GetCurrentProcessId()) +
           L"_" + tag + L".tsv";
}

} // namespace

int RunDailySchedulerTests() {
    using namespace tasknotes::schedule;
    using namespace tasknotes::todo;
    gDailySchedFailures = 0;

    // 1. Date formatting & TSV serialization round-trips (multi-line & Unicode)
    const std::wstring today = DailyScheduler::CurrentLocalDate();
    ExpectTrue(today.size() == 10 && today[4] == L'-' && today[7] == L'-',
               "DailySched_CurrentLocalDateFormatYmd");
    ExpectTrue(DailyScheduler::FormatFriendlyDateLabel(L"2027-01-02", L"2027-01-02") ==
                   L"Today \x00B7 Jan 2, 2027",
               "DailySched_FriendlyDateLabelToday");
    ExpectTrue(DailyScheduler::FormatFriendlyDateLabel(L"2027-01-01", L"2027-01-02") ==
                   L"Jan 1, 2027",
               "DailySched_FriendlyDateLabelPastDay");

    std::vector<DailyScheduledTask> sampleTasks = {
        {1, L"Morning review\nCheck inbox", true, L"2027-01-01"},
        {2, L"Daily backup\tverify", false, L""},
    };
    const auto serSched   = DailyScheduler::SerializeSchedule(sampleTasks);
    const auto deserSched = DailyScheduler::DeserializeSchedule(serSched);
    ExpectTrue(deserSched.size() == 2 && deserSched[0].text == L"Morning review\nCheck inbox" &&
                   deserSched[0].lastRunDate == L"2027-01-01" && !deserSched[1].enabled,
               "DailySched_ScheduleTsvRoundTrip");

    std::vector<DailyTaskRecord> sampleHist = {
        {L"2027-01-01", 1, L"Morning review\nCheck inbox", true, 1700000100},
        {L"2027-01-01", 2, L"Daily backup", false, 1700000200},
    };
    const auto serHist   = DailyScheduler::SerializeHistory(sampleHist);
    const auto deserHist = DailyScheduler::DeserializeHistory(serHist);
    ExpectTrue(deserHist.size() == 2 && deserHist[0].completed && !deserHist[1].completed &&
                   deserHist[0].taskText == L"Morning review\nCheck inbox",
               "DailySched_HistoryTsvRoundTrip");

    // 2. End-to-end daily refresh, live completion tracking, day rollover, pause & delete
    TempFileGuard schedFile{MakeTempPath(L"sched")};
    TempFileGuard histFile{MakeTempPath(L"hist")};
    TempFileGuard todoFile{MakeTempPath(L"todos")};

    DailyScheduler scheduler(schedFile.path, histFile.path);
    TodoStore      todos(todoFile.path, L"");

    ExpectTrue(scheduler.AddScheduledTask(L"   \n\t ") == 0, "DailySched_RejectsEmptyTemplate");
    const uint64_t s1 = scheduler.AddScheduledTask(L"Drink 2L water");
    const uint64_t s2 = scheduler.AddScheduledTask(L"Evening journal\r\n3 wins");
    const uint64_t s3 = scheduler.AddScheduledTask(L"Paused habit");
    ExpectTrue(s1 != 0 && s2 != 0 && s3 != 0 && scheduler.Tasks().size() == 3,
               "DailySched_AddsTemplates");
    ExpectTrue(scheduler.ToggleScheduledTask(s3) && !scheduler.FindTask(s3)->enabled,
               "DailySched_PauseTemplate");

    // Day 1 refresh: only enabled tasks (s1, s2) injected into TodoStore and logged as uncompleted
    const size_t day1Count = scheduler.RefreshForDate(L"2027-01-01", todos);
    ExpectTrue(day1Count == 2 && todos.Items().size() == 2 &&
                   todos.FindByDailyScheduleId(s1) != nullptr &&
                   todos.FindByDailyScheduleId(s2) != nullptr &&
                   todos.FindByDailyScheduleId(s3) == nullptr,
               "DailySched_Day1RefreshesEnabledTemplatesOnly");

    // Idempotent second refresh on same day does not duplicate or touch state
    ExpectTrue(scheduler.RefreshForDate(L"2027-01-01", todos) == 0 && todos.Items().size() == 2,
               "DailySched_SameDayRefreshIsIdempotent");

    // Mark s1 complete on Day 1, leave s2 uncompleted
    const uint64_t todoS1 = todos.FindByDailyScheduleId(s1)->id;
    ExpectTrue(todos.ToggleTask(todoS1), "DailySched_CompleteTask1OnDay1");
    ExpectTrue(scheduler.RecordTaskStatus(L"2027-01-01", s1, L"Drink 2L water", true),
               "DailySched_RecordDay1Completed");

    const auto day1Recs = scheduler.GetRecordsForDate(L"2027-01-01");
    ExpectTrue(day1Recs.size() == 2 && day1Recs[0].completed && !day1Recs[1].completed,
               "DailySched_Day1HistoryTracksCompleteAndUncomplete");

    // Day 2 rollover: preserves Day 1 records, resets s1 & s2 to unchecked in-place without duplicating
    const size_t day2Count = scheduler.RefreshForDate(L"2027-01-02", todos);
    ExpectTrue(day2Count == 2 && todos.Items().size() == 2 &&
                   !todos.FindByDailyScheduleId(s1)->completed &&
                   !todos.FindByDailyScheduleId(s2)->completed,
               "DailySched_Day2ResetsTasksWithoutDuplicating");

    // Complete both on Day 2
    scheduler.RecordTaskStatus(L"2027-01-02", s1, L"Drink 2L water", true);
    scheduler.RecordTaskStatus(L"2027-01-02", s2, L"Evening journal\n3 wins", true);

    const auto dates = scheduler.GetRecordedDates();
    ExpectTrue(dates.size() == 2 && dates[0] == L"2027-01-02" && dates[1] == L"2027-01-01",
               "DailySched_RecordedDatesSortedNewestFirst");

    const auto summaries = scheduler.GetRecentDaySummaries(7);
    ExpectTrue(summaries.size() == 2 && summaries[0].completed == 2 && summaries[0].total == 2 &&
                   summaries[1].completed == 1 && summaries[1].total == 2,
               "DailySched_RecentDaySummariesAccurate");

    const auto stats1 = scheduler.GetTaskStats(s1, L"2027-01-02");
    const auto stats2 = scheduler.GetTaskStats(s2, L"2027-01-02");
    ExpectTrue(stats1.totalDays == 2 && stats1.completedDays == 2 && stats1.completedToday &&
                   stats2.totalDays == 2 && stats2.completedDays == 1 && stats2.completedToday,
               "DailySched_PerTaskStatsAccurate");

    // Deleting a template keeps its historical records intact
    ExpectTrue(scheduler.DeleteScheduledTask(s1) && scheduler.Tasks().size() == 2 &&
                   scheduler.GetRecordsForDate(L"2027-01-01").size() == 2,
               "DailySched_DeleteTemplatePreservesPastHistory");

    // Disk reload round-trip
    DailyScheduler reloaded(schedFile.path, histFile.path);
    ExpectTrue(reloaded.Load() && reloaded.Tasks().size() == 2 &&
                   reloaded.GetRecordedDates().size() == 2 &&
                   reloaded.GetRecordsForDate(L"2027-01-02").size() == 2,
               "DailySched_ReloadFromDiskPreservesScheduleAndHistory");

    return gDailySchedFailures;
}
