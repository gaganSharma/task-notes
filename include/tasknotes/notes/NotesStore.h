#pragma once

#include "tasknotes/notes/NoteTypes.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tasknotes::notes {

// Zero-dependency persistent multi-page Notepad store.
// Stores lightweight metadata in %LOCALAPPDATA%\TaskNotes\notes\index.tsv and each page's
// UTF-8 text body in %LOCALAPPDATA%\TaskNotes\notes\page_<id>.txt with crash-safe atomic writes
// and a .trash\ directory supporting one-step Undo Delete.
class NotesStore {
public:
    explicit NotesStore(std::wstring storageDir = {});
    ~NotesStore() = default;

    // Loads index.tsv and reconciles any orphaned page_*.txt files on disk.
    bool Load();

    // Creates a new page, writes its body file and index atomically, and returns its metadata.
    NotePageMeta CreatePage(const std::wstring& rawTitle    = {},
                            const std::wstring& initialBody = {});

    // Loads a page's UTF-8 body on demand from disk (normalized to LF '\n').
    std::optional<NotePage> LoadPage(uint64_t id) const;

    // Atomically saves a page's title and body, updates preview/timestamp/stats, and re-sorts.
    bool SavePage(uint64_t id, const std::wstring& rawTitle, const std::wstring& rawBody);

    // Toggles pinned state of a page, re-sorts, and persists index.tsv.
    bool TogglePin(uint64_t id);

    // Soft-deletes a page into .trash\ (enabling UndoLastDelete) and updates index.tsv.
    bool DeletePage(uint64_t id);

    // Restores the most recently soft-deleted page from .trash\.
    std::optional<uint64_t> UndoLastDelete();
    bool                    CanUndoDelete() const noexcept;

    // Metadata accessors (sorted by pinned DESC, updatedUtc DESC, id DESC).
    const std::vector<NotePageMeta>& Pages() const noexcept;
    const NotePageMeta*              FindMeta(uint64_t id) const noexcept;
    size_t                           PageCount() const noexcept;

    // Case-insensitive search across title, preview, and (for queries >= 2 chars) full page body.
    std::vector<NotePageMeta> FilterPages(const std::wstring& query) const;

    const std::wstring& StorageDir() const noexcept;

    // Pure helpers (100% unit-testable without disk I/O):
    static std::wstring              ResolveDefaultStorageDir();
    static std::wstring              FormatPageFilename(uint64_t id);
    static uint64_t                  ParsePageIdFromFilename(const std::wstring& filename) noexcept;
    static std::wstring              ExtractPrimaryHeading(const std::wstring& body);
    static std::wstring              NormalizeTitle(const std::wstring& rawTitle,
                                                    const std::wstring& body);
    static std::wstring              BuildPreview(const std::wstring& body,
                                                  size_t              maxChars     = 120,
                                                  const std::wstring& excludeTitle = {});
    static std::wstring              NormalizeLineEndingsToLf(const std::wstring& text);
    static std::wstring              NormalizeLineEndingsToCrLf(const std::wstring& text);
    static NoteTextStats             ComputeTextStats(const std::wstring& text,
                                                      size_t              caretPos = std::wstring::npos) noexcept;
    static std::string               SerializeIndex(const std::vector<NotePageMeta>& pages);
    static std::vector<NotePageMeta> DeserializeIndex(const std::string& content);
    static std::wstring              FormatTimestampLabel(int64_t utcSeconds);
    static int64_t                   CurrentUtcSeconds() noexcept;

private:
    std::wstring IndexFilePath() const;
    std::wstring PageFilePath(uint64_t id) const;
    std::wstring TrashDirPath() const;
    std::wstring TrashFilePath(uint64_t id) const;

    void SortPages() noexcept;
    bool SaveIndex() const;
    bool ReconcileOrphanFiles();

    std::wstring              storageDir_;
    std::vector<NotePageMeta> pages_{};
    uint64_t                  nextId_         = 1;
    bool                      hasLastDeleted_ = false;
    NotePageMeta              lastDeleted_{};
};

} // namespace tasknotes::notes
