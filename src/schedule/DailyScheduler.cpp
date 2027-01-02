#include "tasknotes/schedule/DailyScheduler.h"

#include "tasknotes/core/Platform.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace tasknotes::schedule {

namespace {

constexpr LONGLONG kMaxFileBytes   = 8LL * 1024 * 1024;
constexpr int64_t  kWinEpochOffset = 11644473600LL;

std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    size_t offset = 0;
    if (utf8.size() >= 3 && static_cast<unsigned char>(utf8[0]) == 0xEF &&
        static_cast<unsigned char>(utf8[1]) == 0xBB &&
        static_cast<unsigned char>(utf8[2]) == 0xBF) {
        offset = 3;
    }
    if (offset >= utf8.size()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data() + offset, static_cast<int>(utf8.size() - offset), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8,
                        0,
                        utf8.data() + offset,
                        static_cast<int>(utf8.size() - offset),
                        out.data(),
                        needed);
    return out;
}

std::string EscapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string UnescapeField(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char next = s[++i];
            if (next == 't') {
                out.push_back('\t');
            } else if (next == 'n') {
                out.push_back('\n');
            } else if (next == 'r') {
                out.push_back('\r');
            } else {
                out.push_back(next);
            }
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

void EnsureDirectoryRecursive(const std::wstring& dir) {
    if (dir.empty()) {
        return;
    }
    const DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return;
    }
    size_t pos = 0;
    if (dir.size() >= 2 && dir[1] == L':') {
        pos = 3;
    }
    while (pos < dir.size()) {
        const size_t       slash = dir.find_first_of(L"\\/", pos);
        const std::wstring sub   = (slash == std::wstring::npos) ? dir : dir.substr(0, slash);
        if (!sub.empty()) {
            CreateDirectoryW(sub.c_str(), nullptr);
        }
        if (slash == std::wstring::npos) {
            break;
        }
        pos = slash + 1;
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

bool FileExists(const std::wstring& path) noexcept {
    if (path.empty()) {
        return false;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

bool ReadFileUtf8(const std::wstring& path, std::string& outContent) {
    outContent.clear();
    HANDLE file = CreateFileW(path.c_str(),
                              GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr,
                              OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > kMaxFileBytes) {
        CloseHandle(file);
        return false;
    }
    if (size.QuadPart == 0) {
        CloseHandle(file);
        return true;
    }
    outContent.resize(static_cast<size_t>(size.QuadPart));
    DWORD      bytesRead = 0;
    const BOOL ok        = ReadFile(
        file, outContent.data(), static_cast<DWORD>(outContent.size()), &bytesRead, nullptr);
    CloseHandle(file);
    if (!ok) {
        outContent.clear();
        return false;
    }
    outContent.resize(bytesRead);
    return true;
}

bool WriteFileAtomicUtf8(const std::wstring& targetPath, const std::string& data) {
    if (targetPath.empty()) {
        return false;
    }
    const size_t slash = targetPath.find_last_of(L"\\/");
    if (slash != std::wstring::npos && slash > 0) {
        EnsureDirectoryRecursive(targetPath.substr(0, slash));
    }

    const std::wstring tmpPath = targetPath + L".tmp";
    HANDLE             file    = CreateFileW(tmpPath.c_str(),
                                             GENERIC_WRITE,
                                             0,
                                             nullptr,
                                             CREATE_ALWAYS,
                                             FILE_ATTRIBUTE_NORMAL,
                                             nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD      written = 0;
    const BOOL ok      = data.empty() ||
                    WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    if (ok) {
        FlushFileBuffers(file);
    }
    CloseHandle(file);

    if (!ok || written != data.size()) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    if (MoveFileExW(tmpPath.c_str(),
                    targetPath.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == FALSE) {
        DeleteFileW(tmpPath.c_str());
        return false;
    }
    return true;
}

std::wstring ResolveBaseAppDataDir() {
    wchar_t     buf[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\TaskNotes";
    }
    return {};
}

} // namespace

DailyScheduler::DailyScheduler(std::wstring schedulePath, std::wstring historyPath)
    : schedulePath_(schedulePath.empty() ? ResolveDefaultSchedulePath() : std::move(schedulePath)),
      historyPath_(historyPath.empty() ? ResolveDefaultHistoryPath() : std::move(historyPath)) {}

std::wstring DailyScheduler::ResolveDefaultSchedulePath() {
    const std::wstring base = ResolveBaseAppDataDir();
    return base.empty() ? L"daily_schedule.tsv" : (base + L"\\daily_schedule.tsv");
}

std::wstring DailyScheduler::ResolveDefaultHistoryPath() {
    const std::wstring base = ResolveBaseAppDataDir();
    return base.empty() ? L"daily_history.tsv" : (base + L"\\daily_history.tsv");
}

std::wstring DailyScheduler::CurrentLocalDate() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"%04u-%02u-%02u", st.wYear, st.wMonth, st.wDay);
    return std::wstring(buf);
}

int64_t DailyScheduler::CurrentUtcSeconds() noexcept {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER ui{};
    ui.LowPart         = ft.dwLowDateTime;
    ui.HighPart        = ft.dwHighDateTime;
    const int64_t secs = static_cast<int64_t>(ui.QuadPart / 10000000ULL) - kWinEpochOffset;
    return (secs > 0) ? secs : 0;
}

std::wstring DailyScheduler::FormatFriendlyDateLabel(const std::wstring& dateYmd,
                                                     const std::wstring& todayYmd) {
    if (dateYmd.empty()) {
        return L"No Date";
    }
    std::wstring shortDate = dateYmd;
    if (dateYmd.size() == 10 && dateYmd[4] == L'-' && dateYmd[7] == L'-') {
        static constexpr const wchar_t* kMonths[12] = {L"Jan", L"Feb", L"Mar", L"Apr",
                                                       L"May", L"Jun", L"Jul", L"Aug",
                                                       L"Sep", L"Oct", L"Nov", L"Dec"};
        try {
            const int y = std::stoi(dateYmd.substr(0, 4));
            const int m = std::stoi(dateYmd.substr(5, 2));
            const int d = std::stoi(dateYmd.substr(8, 2));
            if (m >= 1 && m <= 12 && d >= 1 && d <= 31) {
                wchar_t buf[48]{};
                std::swprintf(buf, ARRAYSIZE(buf), L"%ls %d, %d", kMonths[m - 1], d, y);
                shortDate = buf;
            }
        } catch (...) {
        }
    }
    if (!todayYmd.empty() && dateYmd == todayYmd) {
        return L"Today \x00B7 " + shortDate;
    }
    return shortDate;
}

std::string DailyScheduler::SerializeSchedule(const std::vector<DailyScheduledTask>& tasks) {
    std::ostringstream oss;
    for (const auto& t : tasks) {
        oss << t.id << '\t' << (t.enabled ? '1' : '0') << '\t'
            << EscapeField(WideToUtf8(t.lastRunDate)) << '\t'
            << EscapeField(WideToUtf8(t.text)) << '\n';
    }
    return oss.str();
}

std::vector<DailyScheduledTask> DailyScheduler::DeserializeSchedule(const std::string& content) {
    std::vector<DailyScheduledTask> result;
    std::istringstream              iss(content);
    std::string                     line;
    std::unordered_set<uint64_t>    seenIds;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const size_t t1 = line.find('\t');
        if (t1 == std::string::npos) continue;
        const size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos) continue;
        const size_t t3 = line.find('\t', t2 + 1);
        if (t3 == std::string::npos) continue;

        DailyScheduledTask task{};
        try {
            task.id = std::stoull(line.substr(0, t1));
        } catch (...) {
            continue;
        }
        if (task.id == 0 || !seenIds.insert(task.id).second) {
            continue;
        }
        task.enabled     = (line.substr(t1 + 1, t2 - t1 - 1) == "1");
        task.lastRunDate = todo::TodoStore::TrimWhitespace(
            Utf8ToWide(UnescapeField(line.substr(t2 + 1, t3 - t2 - 1))));
        task.text = todo::TodoStore::NormalizeLineEndings(
            todo::TodoStore::TrimWhitespace(Utf8ToWide(UnescapeField(line.substr(t3 + 1)))));
        if (!task.text.empty()) {
            result.push_back(std::move(task));
        }
    }
    return result;
}

std::string DailyScheduler::SerializeHistory(const std::vector<DailyTaskRecord>& records) {
    std::ostringstream oss;
    for (const auto& r : records) {
        oss << EscapeField(WideToUtf8(r.date)) << '\t' << r.scheduleId << '\t'
            << (r.completed ? '1' : '0') << '\t' << r.updatedUtc << '\t'
            << EscapeField(WideToUtf8(r.taskText)) << '\n';
    }
    return oss.str();
}

std::vector<DailyTaskRecord> DailyScheduler::DeserializeHistory(const std::string& content) {
    std::vector<DailyTaskRecord> result;
    std::istringstream           iss(content);
    std::string                  line;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        size_t tabs[4]{};
        size_t start = 0;
        bool   valid = true;
        for (int i = 0; i < 4; ++i) {
            const size_t pos = line.find('\t', start);
            if (pos == std::string::npos) {
                valid = false;
                break;
            }
            tabs[i] = pos;
            start   = pos + 1;
        }
        if (!valid) {
            continue;
        }

        DailyTaskRecord rec{};
        rec.date = todo::TodoStore::TrimWhitespace(Utf8ToWide(UnescapeField(line.substr(0, tabs[0]))));
        if (rec.date.empty()) {
            continue;
        }
        try {
            rec.scheduleId = std::stoull(line.substr(tabs[0] + 1, tabs[1] - tabs[0] - 1));
            rec.completed  = (line.substr(tabs[1] + 1, tabs[2] - tabs[1] - 1) == "1");
            rec.updatedUtc = std::stoll(line.substr(tabs[2] + 1, tabs[3] - tabs[2] - 1));
        } catch (...) {
            continue;
        }
        rec.taskText = todo::TodoStore::NormalizeLineEndings(
            todo::TodoStore::TrimWhitespace(Utf8ToWide(UnescapeField(line.substr(tabs[3] + 1)))));
        if (rec.taskText.empty()) {
            continue;
        }

        // Deduplicate by (date, scheduleId) keeping latest entry
        bool replaced = false;
        if (rec.scheduleId != 0) {
            for (auto& existing : result) {
                if (existing.date == rec.date && existing.scheduleId == rec.scheduleId) {
                    existing = rec;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced) {
            result.push_back(std::move(rec));
        }
    }
    return result;
}

bool DailyScheduler::Load() {
    tasks_.clear();
    history_.clear();
    nextId_ = 1;

    bool loadedAny = false;
    std::string raw;
    if (FileExists(schedulePath_) && ReadFileUtf8(schedulePath_, raw)) {
        tasks_    = DeserializeSchedule(raw);
        loadedAny = true;
    }
    if (FileExists(historyPath_) && ReadFileUtf8(historyPath_, raw)) {
        history_  = DeserializeHistory(raw);
        loadedAny = true;
    }

    for (const auto& t : tasks_) {
        if (t.id >= nextId_) {
            nextId_ = t.id + 1;
        }
    }
    for (const auto& r : history_) {
        if (r.scheduleId >= nextId_) {
            nextId_ = r.scheduleId + 1;
        }
    }
    return loadedAny;
}

bool DailyScheduler::SaveSchedule() const {
    return WriteFileAtomicUtf8(schedulePath_, SerializeSchedule(tasks_));
}

bool DailyScheduler::SaveHistory() const {
    return WriteFileAtomicUtf8(historyPath_, SerializeHistory(history_));
}

uint64_t DailyScheduler::AddScheduledTask(const std::wstring& rawText) {
    const std::wstring trimmed =
        todo::TodoStore::NormalizeLineEndings(todo::TodoStore::TrimWhitespace(rawText));
    if (trimmed.empty()) {
        return 0;
    }

    DailyScheduledTask task{};
    task.id      = nextId_++;
    task.text    = trimmed;
    task.enabled = true;
    tasks_.push_back(std::move(task));
    SaveSchedule();
    return tasks_.back().id;
}

bool DailyScheduler::ToggleScheduledTask(uint64_t id) {
    for (auto& t : tasks_) {
        if (t.id == id) {
            t.enabled = !t.enabled;
            SaveSchedule();
            return true;
        }
    }
    return false;
}

bool DailyScheduler::DeleteScheduledTask(uint64_t id) {
    const auto it = std::find_if(
        tasks_.begin(), tasks_.end(), [id](const DailyScheduledTask& t) { return t.id == id; });
    if (it == tasks_.end()) {
        return false;
    }
    tasks_.erase(it);
    SaveSchedule();
    return true;
}

DailyTaskRecord* DailyScheduler::FindHistoryRecord(const std::wstring& dateYmd,
                                                   uint64_t            scheduleId) noexcept {
    for (auto& r : history_) {
        if (r.date == dateYmd && r.scheduleId == scheduleId) {
            return &r;
        }
    }
    return nullptr;
}

bool DailyScheduler::RecordTaskStatus(const std::wstring& dateYmd,
                                      uint64_t            scheduleId,
                                      const std::wstring& taskText,
                                      bool                completed) {
    if (dateYmd.empty() || scheduleId == 0) {
        return false;
    }
    const std::wstring cleanText =
        todo::TodoStore::NormalizeLineEndings(todo::TodoStore::TrimWhitespace(taskText));
    const int64_t now = CurrentUtcSeconds();

    if (DailyTaskRecord* existing = FindHistoryRecord(dateYmd, scheduleId)) {
        existing->completed  = completed;
        existing->updatedUtc = now;
        if (!cleanText.empty()) {
            existing->taskText = cleanText;
        }
    } else {
        std::wstring finalText = cleanText;
        if (finalText.empty()) {
            if (const DailyScheduledTask* tpl = FindTask(scheduleId)) {
                finalText = tpl->text;
            }
        }
        if (finalText.empty()) {
            return false;
        }
        history_.push_back(DailyTaskRecord{dateYmd, scheduleId, finalText, completed, now});
    }
    return SaveHistory();
}

size_t DailyScheduler::RefreshForDate(const std::wstring& dateYmd,
                                      todo::TodoStore&    todoStore,
                                      bool                forceResetAll) {
    if (dateYmd.empty() || tasks_.empty()) {
        return 0;
    }

    bool   scheduleDirty  = false;
    bool   historyDirty   = false;
    size_t refreshedCount = 0;
    const int64_t now     = CurrentUtcSeconds();

    // 1. Finalize any prior-day completion status from TodoStore before resetting linked tasks
    for (const auto& t : tasks_) {
        if (!t.lastRunDate.empty() && t.lastRunDate != dateYmd) {
            const todo::TodoItem* existingTodo = todoStore.FindByDailyScheduleId(t.id);
            DailyTaskRecord*      prevRec      = FindHistoryRecord(t.lastRunDate, t.id);
            if (existingTodo != nullptr) {
                if (prevRec != nullptr) {
                    if (prevRec->completed != existingTodo->completed) {
                        prevRec->completed  = existingTodo->completed;
                        prevRec->updatedUtc = now;
                        historyDirty        = true;
                    }
                } else {
                    history_.push_back(DailyTaskRecord{
                        t.lastRunDate, t.id, t.text, existingTodo->completed, now});
                    historyDirty = true;
                }
            } else if (prevRec == nullptr && t.enabled) {
                history_.push_back(DailyTaskRecord{t.lastRunDate, t.id, t.text, false, now});
                historyDirty = true;
            }
        }
    }

    // 2. Refresh enabled templates in reverse so tasks_[0] ends up at the top of TodoStore
    for (auto it = tasks_.rbegin(); it != tasks_.rend(); ++it) {
        DailyScheduledTask& t = *it;
        if (!t.enabled) {
            continue;
        }
        const bool needsRefresh = forceResetAll || (t.lastRunDate != dateYmd);
        if (needsRefresh) {
            todoStore.UpsertDailyTask(t.id, t.text, /*resetToUncompleted=*/true);
            t.lastRunDate = dateYmd;
            scheduleDirty = true;
            ++refreshedCount;

            if (DailyTaskRecord* todayRec = FindHistoryRecord(dateYmd, t.id)) {
                todayRec->taskText   = t.text;
                todayRec->completed  = false;
                todayRec->updatedUtc = now;
            } else {
                history_.push_back(DailyTaskRecord{dateYmd, t.id, t.text, false, now});
            }
            historyDirty = true;
        } else {
            // Already refreshed today: make sure today's history record exists
            if (FindHistoryRecord(dateYmd, t.id) == nullptr) {
                const todo::TodoItem* existingTodo = todoStore.FindByDailyScheduleId(t.id);
                const bool            done = (existingTodo != nullptr) && existingTodo->completed;
                history_.push_back(DailyTaskRecord{dateYmd, t.id, t.text, done, now});
                historyDirty = true;
            }
        }
    }

    if (scheduleDirty) {
        SaveSchedule();
    }
    if (historyDirty) {
        SaveHistory();
    }
    return refreshedCount;
}

const std::vector<DailyScheduledTask>& DailyScheduler::Tasks() const noexcept {
    return tasks_;
}

const DailyScheduledTask* DailyScheduler::FindTask(uint64_t id) const noexcept {
    for (const auto& t : tasks_) {
        if (t.id == id) {
            return &t;
        }
    }
    return nullptr;
}

const std::vector<DailyTaskRecord>& DailyScheduler::History() const noexcept {
    return history_;
}

std::vector<std::wstring> DailyScheduler::GetRecordedDates() const {
    std::set<std::wstring, std::greater<std::wstring>> uniqueDates;
    for (const auto& r : history_) {
        if (!r.date.empty()) {
            uniqueDates.insert(r.date);
        }
    }
    return std::vector<std::wstring>(uniqueDates.begin(), uniqueDates.end());
}

std::vector<DailyTaskRecord> DailyScheduler::GetRecordsForDate(const std::wstring& dateYmd) const {
    std::vector<DailyTaskRecord> out;
    for (const auto& r : history_) {
        if (r.date == dateYmd) {
            out.push_back(r);
        }
    }
    std::sort(out.begin(), out.end(), [](const DailyTaskRecord& a, const DailyTaskRecord& b) {
        return a.scheduleId < b.scheduleId;
    });
    return out;
}

std::vector<DailyDaySummary> DailyScheduler::GetRecentDaySummaries(size_t maxDays) const {
    std::vector<DailyDaySummary> out;
    const auto                   dates = GetRecordedDates();
    const size_t                 count = std::min(maxDays, dates.size());
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const auto      recs = GetRecordsForDate(dates[i]);
        DailyDaySummary s{};
        s.date  = dates[i];
        s.total = recs.size();
        for (const auto& r : recs) {
            if (r.completed) {
                ++s.completed;
            }
        }
        out.push_back(std::move(s));
    }
    return out;
}

DailyTaskStats DailyScheduler::GetTaskStats(uint64_t            scheduleId,
                                            const std::wstring& todayYmd) const noexcept {
    DailyTaskStats stats{};
    for (const auto& r : history_) {
        if (r.scheduleId != scheduleId) {
            continue;
        }
        ++stats.totalDays;
        if (r.completed) {
            ++stats.completedDays;
        }
        if (r.date == todayYmd) {
            stats.hasRecordToday = true;
            stats.completedToday = r.completed;
        }
    }
    return stats;
}

} // namespace tasknotes::schedule
