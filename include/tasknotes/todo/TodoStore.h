#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace tasknotes::todo {

struct TodoItem {
    uint64_t     id              = 0;
    std::wstring text;
    bool         completed       = false;
    uint64_t     dailyScheduleId = 0; // Non-zero when managed by Auto Daily Scheduler
};

// Zero-dependency persistent To-Do checklist store.
// Persists items as UTF-8 escaped TSV lines under %LOCALAPPDATA%\TaskNotes\todos.tsv.
// On first launch, automatically imports legacy tasks from %LOCALAPPDATA%\NetSpeedTaskbar\todos.tsv
// when the TaskNotes file does not exist yet.
class TodoStore {
public:
    explicit TodoStore(std::wstring storagePath = {}, std::wstring legacyImportPath = {});
    ~TodoStore() = default;

    // Loads tasks from storagePath_ (auto-importing from legacyImportPath_ on first run if present).
    bool Load();

    // Saves current task list to storagePath_ (creating parent directory if needed).
    bool Save() const;

    // Trims whitespace, rejects empty text, inserts new task at the TOP (index 0), and saves.
    // Returns the newly assigned task ID, or 0 if text was empty/whitespace-only.
    uint64_t AddTask(const std::wstring& rawText);

    // Inserts or refreshes a recurring daily task linked by scheduleId without creating duplicates.
    // Returns the task's ID, or 0 if rawText is empty.
    uint64_t UpsertDailyTask(uint64_t            scheduleId,
                             const std::wstring& rawText,
                             bool                resetToUncompleted = true);

    // Detaches any checklist item linked to scheduleId (preserving the item as a normal task).
    bool UnlinkDailyScheduleId(uint64_t scheduleId);

    // Toggles completed state of the task with the given ID and saves.
    bool ToggleTask(uint64_t id);

    // Deletes the task with the given ID and saves.
    bool DeleteTask(uint64_t id);

    // Removes all completed tasks and saves. Returns number of removed tasks.
    size_t ClearCompleted();

    const std::vector<TodoItem>& Items() const noexcept;
    const TodoItem*              FindById(uint64_t id) const noexcept;
    const TodoItem*              FindByDailyScheduleId(uint64_t scheduleId) const noexcept;
    size_t                       PendingCount() const noexcept;
    size_t                       CompletedCount() const noexcept;

    // Pure helpers (unit-testable without disk I/O):
    static std::wstring          TrimWhitespace(const std::wstring& text);
    static std::wstring          NormalizeLineEndings(const std::wstring& text);
    static std::string           Serialize(const std::vector<TodoItem>& items);
    static std::vector<TodoItem> Deserialize(const std::string& content);
    static std::wstring          ResolveDefaultStoragePath();
    static std::wstring          ResolveLegacyNetSpeedPath();

private:
    bool LoadFromFile(const std::wstring& path);

    std::wstring          storagePath_;
    std::wstring          legacyImportPath_;
    std::vector<TodoItem> items_{};
    uint64_t              nextId_ = 1;
};

} // namespace tasknotes::todo
