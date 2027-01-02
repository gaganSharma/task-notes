#include "tasknotes/core/Platform.h"
#include "tasknotes/todo/TodoStore.h"

#include <iostream>
#include <string>

namespace {

int gTodoFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gTodoFailures;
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
    return std::wstring(dir) + L"tasknotes_test_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
           tag + L".tsv";
}

} // namespace

int RunTodoTests() {
    using namespace tasknotes::todo;
    gTodoFailures = 0;

    ExpectTrue(TodoStore::TrimWhitespace(L"  hello world \t\r\n ") == L"hello world",
               "Todo_TrimWhitespace");
    ExpectTrue(TodoStore::NormalizeLineEndings(L"Line 1\r\nLine 2\rLine 3\nLine 4") ==
                   L"Line 1\nLine 2\nLine 3\nLine 4",
               "Todo_NormalizeLineEndingsToLf");

    TempFileGuard storeFile{MakeTempPath(L"main")};
    TodoStore     store(storeFile.path, L"");

    ExpectTrue(store.AddTask(L"   \t\n  ") == 0, "Todo_RejectEmptyTask");
    const uint64_t id1 = store.AddTask(L"First task");
    const uint64_t id2 = store.AddTask(L"Second task (top)");
    ExpectTrue(id1 != 0 && id2 != 0 && id2 > id1, "Todo_AssignsMonotonicIds");
    ExpectTrue(store.Items().size() == 2, "Todo_CountIsTwo");
    ExpectTrue(store.Items()[0].text == L"Second task (top)", "Todo_TopInsertOrdering");
    ExpectTrue(store.PendingCount() == 2 && store.CompletedCount() == 0, "Todo_InitialCounts");

    ExpectTrue(store.ToggleTask(id2), "Todo_ToggleExisting");
    ExpectTrue(store.PendingCount() == 1 && store.CompletedCount() == 1, "Todo_CountsAfterToggle");
    ExpectTrue(!store.ToggleTask(99999), "Todo_ToggleUnknownReturnsFalse");

    const std::wstring longText(300, L'A');
    const uint64_t     id3 = store.AddTask(longText + L"\twith\\escapes\nline");
    ExpectTrue(id3 != 0, "Todo_LongEscapedTextAdded");

    const uint64_t idMulti = store.AddTask(L"  Buy milk\r\nCheck expiry\r\nReturn bottles  ");
    ExpectTrue(idMulti != 0 && store.Items()[0].text == L"Buy milk\nCheck expiry\nReturn bottles",
               "Todo_MultiLineTaskPreservesInternalNewlines");

    // Disk round-trip
    TodoStore reloaded(storeFile.path, L"");
    ExpectTrue(reloaded.Load(), "Todo_ReloadFromDisk");
    ExpectTrue(reloaded.Items().size() == 4, "Todo_ReloadPreservesCount");
    ExpectTrue(reloaded.Items()[0].text == L"Buy milk\nCheck expiry\nReturn bottles",
               "Todo_ReloadPreservesMultiLineTask");
    ExpectTrue(reloaded.Items()[1].text == longText + L"\twith\\escapes\nline",
               "Todo_ReloadPreservesEscapesAndLength");
    ExpectTrue(reloaded.Items()[2].completed, "Todo_ReloadPreservesCompleted");

    ExpectTrue(reloaded.ClearCompleted() == 1, "Todo_ClearCompletedRemovesOne");
    ExpectTrue(reloaded.DeleteTask(idMulti), "Todo_DeleteMultiLineTaskRemovesItem");
    ExpectTrue(reloaded.DeleteTask(id1), "Todo_DeleteTaskRemovesItem");
    ExpectTrue(reloaded.Items().size() == 1, "Todo_RemainingCountIsOne");

    // One-time automatic migration from legacy NetSpeedTaskbar todos.tsv
    TempFileGuard legacyFile{MakeTempPath(L"legacy")};
    TempFileGuard migratedFile{MakeTempPath(L"migrated")};
    {
        TodoStore legacy(legacyFile.path, L"");
        legacy.AddTask(L"Legacy note from NetSpeedTaskbar");
    }
    TodoStore migrated(migratedFile.path, legacyFile.path);
    ExpectTrue(migrated.Load(), "Todo_AutoMigratesFromLegacyFile");
    ExpectTrue(migrated.Items().size() == 1 &&
                   migrated.Items()[0].text == L"Legacy note from NetSpeedTaskbar",
               "Todo_MigratedContentMatches");
    ExpectTrue(GetFileAttributesW(migratedFile.path.c_str()) != INVALID_FILE_ATTRIBUTES,
               "Todo_MigrationPersistsNewFile");

    // Daily scheduled task upsert, idempotent refresh without duplicates, 4-column TSV round-trip & unlink
    TempFileGuard dailyFile{MakeTempPath(L"daily")};
    TodoStore     dailyStore(dailyFile.path, L"");
    const uint64_t dId1 = dailyStore.UpsertDailyTask(42, L"Morning standup\r\nCheck metrics", true);
    ExpectTrue(dId1 != 0 && dailyStore.FindByDailyScheduleId(42) != nullptr &&
                   dailyStore.FindByDailyScheduleId(42)->text == L"Morning standup\nCheck metrics" &&
                   !dailyStore.FindByDailyScheduleId(42)->completed,
               "Todo_UpsertDailyTaskInsertsLinkedItem");

    ExpectTrue(dailyStore.ToggleTask(dId1) && dailyStore.FindById(dId1)->completed,
               "Todo_ToggleDailyLinkedTaskMarksComplete");

    // Next-day refresh updates same item in-place (no duplicate!) and resets completed -> false
    const uint64_t dId2 = dailyStore.UpsertDailyTask(42, L"Morning standup", true);
    ExpectTrue(dId2 == dId1 && dailyStore.Items().size() == 1 &&
                   !dailyStore.FindById(dId1)->completed &&
                   dailyStore.FindById(dId1)->text == L"Morning standup",
               "Todo_UpsertDailyTaskResetsWithoutDuplicating");

    // Disk persistence preserves 4th column dailyScheduleId alongside legacy 3-column items
    dailyStore.AddTask(L"One-off task");
    TodoStore dailyReloaded(dailyFile.path, L"");
    ExpectTrue(dailyReloaded.Load() && dailyReloaded.Items().size() == 2 &&
                   dailyReloaded.FindByDailyScheduleId(42) != nullptr &&
                   dailyReloaded.FindByDailyScheduleId(42)->id == dId1,
               "Todo_ReloadPreservesDailyScheduleId");

    ExpectTrue(dailyReloaded.UnlinkDailyScheduleId(42) &&
                   dailyReloaded.FindByDailyScheduleId(42) == nullptr &&
                   dailyReloaded.Items().size() == 2,
               "Todo_UnlinkDailyScheduleIdPreservesChecklistItem");

    return gTodoFailures;
}
