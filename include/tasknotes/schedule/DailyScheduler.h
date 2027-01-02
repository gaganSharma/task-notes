#pragma once

#include "tasknotes/todo/TodoStore.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tasknotes::schedule {

// Recurring daily task definition persisted in %LOCALAPPDATA%\TaskNotes\daily_schedule.tsv.
struct DailyScheduledTask {
    uint64_t     id      = 0;
    std::wstring text; // LF-normalized text (supports multi-line tasks)
    bool         enabled = true;
    std::wstring lastRunDate; // Local "YYYY-MM-DD" when last refreshed into TodoStore
};

// Per-day completion status record persisted in %LOCALAPPDATA%\TaskNotes\daily_history.tsv.
struct DailyTaskRecord {
    std::wstring date;       // Local "YYYY-MM-DD"
    uint64_t     scheduleId = 0;
    std::wstring taskText;   // Snapshot preserved even if template is later deleted
    bool         completed  = false;
    int64_t      updatedUtc = 0;
};

struct DailyDaySummary {
    std::wstring date;
    size_t       total     = 0;
    size_t       completed = 0;
};

struct DailyTaskStats {
    size_t totalDays      = 0;
    size_t completedDays  = 0;
    bool   completedToday = false;
    bool   hasRecordToday = false;
};

// Zero-dependency Auto Daily Scheduler:
// Refreshes enabled recurring tasks into TodoStore once per calendar day (idempotent)
// and records daily completed/uncompleted status history to disk.
class DailyScheduler {
public:
    explicit DailyScheduler(std::wstring schedulePath = {}, std::wstring historyPath = {});
    ~DailyScheduler() = default;

    // Loads daily_schedule.tsv and daily_history.tsv from disk.
    bool Load();
    bool SaveSchedule() const;
    bool SaveHistory() const;

    // Recurring task template CRUD
    uint64_t AddScheduledTask(const std::wstring& rawText);
    bool     ToggleScheduledTask(uint64_t id);
    bool     DeleteScheduledTask(uint64_t id);

    // Refreshes all enabled tasks whose lastRunDate != dateYmd into todoStore (or all enabled
    // tasks when forceResetAll is true). Finalizes any pending prior-day record before reset.
    // Returns the number of tasks refreshed into todoStore.
    size_t RefreshForDate(const std::wstring& dateYmd,
                          todo::TodoStore&    todoStore,
                          bool                forceResetAll = false);

    // Records or updates a task's daily completed/uncompleted status for dateYmd.
    bool RecordTaskStatus(const std::wstring& dateYmd,
                          uint64_t            scheduleId,
                          const std::wstring& taskText,
                          bool                completed);

    const std::vector<DailyScheduledTask>& Tasks() const noexcept;
    const DailyScheduledTask*              FindTask(uint64_t id) const noexcept;
    const std::vector<DailyTaskRecord>&    History() const noexcept;

    // History queries for UI reporting
    std::vector<std::wstring>    GetRecordedDates() const; // Newest first ("YYYY-MM-DD")
    std::vector<DailyTaskRecord> GetRecordsForDate(const std::wstring& dateYmd) const;
    std::vector<DailyDaySummary> GetRecentDaySummaries(size_t maxDays = 7) const;
    DailyTaskStats               GetTaskStats(uint64_t            scheduleId,
                                              const std::wstring& todayYmd) const noexcept;

    // Pure helpers (100% unit-testable without disk I/O):
    static std::wstring                    ResolveDefaultSchedulePath();
    static std::wstring                    ResolveDefaultHistoryPath();
    static std::wstring                    CurrentLocalDate();
    static int64_t                         CurrentUtcSeconds() noexcept;
    static std::wstring                    FormatFriendlyDateLabel(const std::wstring& dateYmd,
                                                                   const std::wstring& todayYmd);
    static std::string                     SerializeSchedule(const std::vector<DailyScheduledTask>& tasks);
    static std::vector<DailyScheduledTask> DeserializeSchedule(const std::string& content);
    static std::string                     SerializeHistory(const std::vector<DailyTaskRecord>& records);
    static std::vector<DailyTaskRecord>    DeserializeHistory(const std::string& content);

private:
    DailyTaskRecord* FindHistoryRecord(const std::wstring& dateYmd, uint64_t scheduleId) noexcept;

    std::wstring                    schedulePath_;
    std::wstring                    historyPath_;
    std::vector<DailyScheduledTask> tasks_{};
    std::vector<DailyTaskRecord>    history_{};
    uint64_t                        nextId_ = 1;
};

} // namespace tasknotes::schedule
