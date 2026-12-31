#include "tasknotes/core/Platform.h"
#include "tasknotes/notes/NotesStore.h"

#include <iostream>
#include <string>

namespace {

int gNotesStoreFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gNotesStoreFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

void RemoveDirectoryRecursive(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE           find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") {
                continue;
            }
            const std::wstring full = dir + L"\\" + name;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                RemoveDirectoryRecursive(full);
            } else {
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(find, &fd) != FALSE);
        FindClose(find);
    }
    RemoveDirectoryW(dir.c_str());
}

struct TempDirGuard {
    std::wstring path;
    ~TempDirGuard() {
        if (!path.empty()) {
            RemoveDirectoryRecursive(path);
        }
    }
};

std::wstring MakeTempDir(const wchar_t* tag) {
    wchar_t base[MAX_PATH]{};
    GetTempPathW(MAX_PATH, base);
    return std::wstring(base) + L"tasknotes_notes_test_" +
           std::to_wstring(GetCurrentProcessId()) + L"_" + tag;
}

bool WriteRawBytes(const std::wstring& path, const std::string& bytes) {
    HANDLE f = CreateFileW(
        path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        return false;
    }
    DWORD      written = 0;
    const BOOL ok      = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(f);
    return ok && written == bytes.size();
}

} // namespace

int RunNotesStoreTests() {
    using namespace tasknotes::notes;
    gNotesStoreFailures = 0;

    // Pure helpers: filename formatting & parsing
    ExpectTrue(NotesStore::FormatPageFilename(1) == L"page_000001.txt",
               "Notes_FormatPageFilenameZeroPadded");
    ExpectTrue(NotesStore::ParsePageIdFromFilename(L"page_000042.txt") == 42,
               "Notes_ParsePageIdValid");
    ExpectTrue(NotesStore::ParsePageIdFromFilename(L"PAGE_7.TXT") == 7,
               "Notes_ParsePageIdCaseInsensitive");
    ExpectTrue(NotesStore::ParsePageIdFromFilename(L"notes.txt") == 0,
               "Notes_ParsePageIdRejectsInvalidPrefix");
    ExpectTrue(NotesStore::ParsePageIdFromFilename(L"page_abc.txt") == 0,
               "Notes_ParsePageIdRejectsNonDigits");

    // Line ending normalization
    ExpectTrue(NotesStore::NormalizeLineEndingsToLf(L"a\r\nb\rc\nd") == L"a\nb\nc\nd",
               "Notes_NormalizeToLf");
    ExpectTrue(NotesStore::NormalizeLineEndingsToCrLf(L"a\nb\r\nc") == L"a\r\nb\r\nc",
               "Notes_NormalizeToCrLf");

    // Title normalization (Primary Heading H1 auto-scraping + explicit precedence) & preview extraction
    ExpectTrue(NotesStore::NormalizeTitle(L"  My\tTitle\nHere ", L"Body") == L"My Title Here",
               "Notes_NormalizeTitleSingleLine");
    ExpectTrue(NotesStore::NormalizeTitle(L"", L"intro line\n# Primary Heading\nBody text") ==
                   L"Primary Heading",
               "Notes_NormalizeTitleScrapesPrimaryHeadingOverIntro");
    ExpectTrue(NotesStore::NormalizeTitle(L"Custom Title", L"# Primary Heading\nBody text") ==
                   L"Custom Title",
               "Notes_NormalizeTitleExplicitOverridesPrimaryHeading");
    ExpectTrue(NotesStore::NormalizeTitle(L"", L"# **Q4** `Release` Plan\nDetails") ==
                   L"Q4 Release Plan",
               "Notes_NormalizeTitleStripsInlineMarkdownInH1");
    ExpectTrue(NotesStore::NormalizeTitle(L"   ", L"\n\nFirst Body Line\nSecond") ==
                   L"First Body Line",
               "Notes_NormalizeTitleFallsBackToFirstBodyLine");
    ExpectTrue(NotesStore::NormalizeTitle(L"", L"   \n\t  ") == L"Untitled Page",
               "Notes_NormalizeTitleEmptyFallback");
    ExpectTrue(NotesStore::BuildPreview(L"  Hello\n\t  world   notes!  ", 50) ==
                   L"Hello world notes!",
               "Notes_BuildPreviewCollapsesWhitespace");
    ExpectTrue(NotesStore::BuildPreview(L"# Sprint Goals\n\nShip **markdown** & `code`",
                                        120,
                                        L"Sprint Goals") == L"Ship markdown & code",
               "Notes_BuildPreviewStripsMarkdownAndSkipsTitleH1");

    // Text statistics (Line, Col, Words, Chars)
    const std::wstring sample = L"Hello world\nSecond line\nThird";
    const auto         sEnd   = NotesStore::ComputeTextStats(sample);
    ExpectTrue(sEnd.line == 3 && sEnd.column == 6 && sEnd.wordCount == 5 &&
                   sEnd.charCount == sample.size(),
               "Notes_ComputeTextStatsAtEnd");
    const auto sMid = NotesStore::ComputeTextStats(sample, 14); // "Hello world\nSe|cond"
    ExpectTrue(sMid.line == 2 && sMid.column == 3, "Notes_ComputeTextStatsMidText");

    // Index TSV serialization round-trip with escaping & Unicode
    std::vector<NotePageMeta> metas = {
        {1, L"Sprint\tPlan\\v1", L"Line1\nLine2", 1700000000, 1700000100, true, 42},
        {2, L"日本語ノート", L"UTF-8 preview", 1700000050, 1700000200, false, 18},
    };
    const std::string serialized   = NotesStore::SerializeIndex(metas);
    const auto        deserialized = NotesStore::DeserializeIndex(serialized);
    ExpectTrue(deserialized.size() == 2, "Notes_IndexRoundTripCount");
    ExpectTrue(deserialized[0].id == 1 && deserialized[0].pinned &&
                   deserialized[0].title == L"Sprint\tPlan\\v1" &&
                   deserialized[0].preview == L"Line1\nLine2",
               "Notes_IndexRoundTripEscapes");
    ExpectTrue(deserialized[1].id == 2 && deserialized[1].title == L"日本語ノート",
               "Notes_IndexRoundTripUnicode");

    // Disk persistence, pin sorting, search, soft-delete + undo, and orphan recovery
    TempDirGuard dirGuard{MakeTempDir(L"crud")};
    NotesStore   store(dirGuard.path);

    const auto p1 = store.CreatePage(L"Alpha Notes", L"Line one\nHidden keyword: quantum");
    const auto p2 = store.CreatePage(L"Beta Scratchpad", L"Meeting agenda and tasks");
    ExpectTrue(p1.id == 1 && p2.id == 2 && store.PageCount() == 2,
               "Notes_CreatePagesMonotonicIds");

    ExpectTrue(store.SavePage(p1.id, L"Alpha Updated", L"Updated body\r\nContains quantum physics"),
               "Notes_SavePageSucceeds");

    const auto p3 = store.CreatePage();
    ExpectTrue(p3.title == L"Untitled Page" &&
                   store.SavePage(p3.id, L"", L"# Auto Scraped H1\n\nClean **preview** line"),
               "Notes_CreateUntitledAndSaveScrapesH1");
    const auto* p3Meta = store.FindMeta(p3.id);
    ExpectTrue(p3Meta != nullptr && p3Meta->title == L"Auto Scraped H1" &&
                   p3Meta->preview == L"Clean preview line",
               "Notes_SavedPageStoresScrapedH1TitleAndCleanPreview");
    ExpectTrue(store.DeletePage(p3.id), "Notes_CleanupAutoTitleTestPage");

    // Pin page 1 so it stays first
    ExpectTrue(store.TogglePin(p1.id), "Notes_TogglePinSucceeds");
    ExpectTrue(store.Pages().front().id == p1.id && store.Pages().front().pinned,
               "Notes_PinnedPageSortsFirst");

    // Search by title and by body content
    const auto byTitle = store.FilterPages(L"scratch");
    ExpectTrue(byTitle.size() == 1 && byTitle[0].id == p2.id, "Notes_SearchMatchesTitle");
    const auto byBody = store.FilterPages(L"physics");
    ExpectTrue(byBody.size() == 1 && byBody[0].id == p1.id, "Notes_SearchMatchesBody");

    // Reload from disk in fresh instance
    NotesStore reloaded(dirGuard.path);
    ExpectTrue(reloaded.Load(), "Notes_ReloadFromDiskSucceeds");
    ExpectTrue(reloaded.PageCount() == 2 && reloaded.Pages()[0].id == p1.id &&
                   reloaded.Pages()[0].pinned,
               "Notes_ReloadPreservesOrderAndPin");
    const auto loadedP1 = reloaded.LoadPage(p1.id);
    ExpectTrue(loadedP1.has_value() &&
                   loadedP1->body == L"Updated body\nContains quantum physics",
               "Notes_ReloadPreservesNormalizedBody");

    // Soft delete + Undo restore
    ExpectTrue(reloaded.DeletePage(p2.id) && reloaded.PageCount() == 1 &&
                   reloaded.CanUndoDelete(),
               "Notes_SoftDeleteMovesToTrash");
    const auto restored = reloaded.UndoLastDelete();
    ExpectTrue(restored.has_value() && *restored == p2.id && reloaded.PageCount() == 2 &&
                   !reloaded.CanUndoDelete(),
               "Notes_UndoDeleteRestoresPage");
    const auto loadedP2 = reloaded.LoadPage(p2.id);
    ExpectTrue(loadedP2.has_value() && loadedP2->body == L"Meeting agenda and tasks",
               "Notes_UndoDeletePreservesBody");

    // Corrupt / missing index recovery from orphaned page_*.txt files (+ UTF-8 BOM tolerance)
    const std::wstring orphanPath = dirGuard.path + L"\\page_000010.txt";
    ExpectTrue(WriteRawBytes(orphanPath, "\xEF\xBB\xBFRecovered Heading\r\nOrphan body text"),
               "Notes_WriteOrphanBomFile");
    DeleteFileW((dirGuard.path + L"\\index.tsv").c_str());

    NotesStore recovered(dirGuard.path);
    ExpectTrue(recovered.Load(), "Notes_RecoversWithoutIndexTsv");
    ExpectTrue(recovered.PageCount() == 3, "Notes_RecoversAllThreePages");
    const auto loadedOrphan = recovered.LoadPage(10);
    ExpectTrue(loadedOrphan.has_value() && loadedOrphan->meta.title == L"Recovered Heading" &&
                   loadedOrphan->body == L"Recovered Heading\nOrphan body text",
               "Notes_OrphanRecoveryStripsBomAndDerivesTitle");

    return gNotesStoreFailures;
}
