#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace tasknotes::notes {

// Lightweight index metadata kept in RAM for fast page listing, sorting, and filtering.
struct NotePageMeta {
    uint64_t     id         = 0;
    std::wstring title;
    std::wstring preview;
    int64_t      createdUtc = 0;
    int64_t      updatedUtc = 0;
    bool         pinned     = false;
    uint32_t     charCount  = 0;
};

// Full note page loaded on demand from %LOCALAPPDATA%\TaskNotes\notes\page_<id>.txt.
struct NotePage {
    NotePageMeta meta{};
    std::wstring body; // Normalized LF ('\n') UTF-8 text
};

// Live caret & document statistics shown in the Notepad status bar.
struct NoteTextStats {
    size_t line      = 1;
    size_t column    = 1;
    size_t wordCount = 0;
    size_t charCount = 0;
};

} // namespace tasknotes::notes
