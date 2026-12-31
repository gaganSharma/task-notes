#include "tasknotes/notes/NotesStore.h"

#include "tasknotes/core/Platform.h"
#include "tasknotes/notes/MarkdownParser.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <sstream>
#include <unordered_set>
#include <utility>

namespace tasknotes::notes {

namespace {

constexpr LONGLONG kMaxPageFileBytes = 16LL * 1024 * 1024; // 16 MB safety ceiling
constexpr LONGLONG kMaxIndexBytes    = 8LL * 1024 * 1024;  // 8 MB safety ceiling
constexpr int64_t  kWinEpochOffset   = 11644473600LL;      // 1601-01-01 -> 1970-01-01

bool IsSpace(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

std::wstring TrimWhitespace(const std::wstring& text) {
    size_t start = 0;
    size_t end   = text.size();
    while (start < end && IsSpace(text[start])) {
        ++start;
    }
    while (end > start && IsSpace(text[end - 1])) {
        --end;
    }
    return text.substr(start, end - start);
}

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
        offset = 3; // Tolerate UTF-8 BOM gracefully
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

std::wstring ToLowerCopy(const std::wstring& s) {
    if (s.empty()) {
        return {};
    }
    std::wstring out = s;
    CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
    return out;
}

bool ContainsCaseInsensitive(const std::wstring& haystack, const std::wstring& needleLower) {
    if (needleLower.empty()) {
        return true;
    }
    if (haystack.size() < needleLower.size()) {
        return false;
    }
    return ToLowerCopy(haystack).find(needleLower) != std::wstring::npos;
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
        pos = 3; // Skip "C:\"
    } else if (dir.size() >= 2 && dir[0] == L'\\' && dir[1] == L'\\') {
        pos = dir.find(L'\\', 2);
        if (pos != std::wstring::npos) {
            pos = dir.find(L'\\', pos + 1);
            if (pos != std::wstring::npos) {
                ++pos;
            }
        }
    }

    while (pos != std::wstring::npos && pos < dir.size()) {
        const size_t slash = dir.find_first_of(L"\\/", pos);
        const std::wstring sub =
            (slash == std::wstring::npos) ? dir : dir.substr(0, slash);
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

bool ReadFileUtf8(const std::wstring& path, LONGLONG maxBytes, std::string& outContent) {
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
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > maxBytes) {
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

int64_t FileTimeToUtcSeconds(const FILETIME& ft) noexcept {
    ULARGE_INTEGER ui{};
    ui.LowPart  = ft.dwLowDateTime;
    ui.HighPart = ft.dwHighDateTime;
    const int64_t secs = static_cast<int64_t>(ui.QuadPart / 10000000ULL) - kWinEpochOffset;
    return (secs > 0) ? secs : 0;
}

FILETIME UtcSecondsToFileTime(int64_t utcSeconds) noexcept {
    const uint64_t ticks =
        static_cast<uint64_t>(std::max<int64_t>(0, utcSeconds) + kWinEpochOffset) * 10000000ULL;
    FILETIME ft{};
    ft.dwLowDateTime  = static_cast<DWORD>(ticks & 0xFFFFFFFFULL);
    ft.dwHighDateTime = static_cast<DWORD>(ticks >> 32);
    return ft;
}

} // namespace

NotesStore::NotesStore(std::wstring storageDir)
    : storageDir_(storageDir.empty() ? ResolveDefaultStorageDir() : std::move(storageDir)) {}

std::wstring NotesStore::ResolveDefaultStorageDir() {
    wchar_t     buf[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\TaskNotes\\notes";
    }
    return L"notes";
}

std::wstring NotesStore::FormatPageFilename(uint64_t id) {
    wchar_t buf[64]{};
    std::swprintf(buf, ARRAYSIZE(buf), L"page_%06llu.txt", static_cast<unsigned long long>(id));
    return std::wstring(buf);
}

uint64_t NotesStore::ParsePageIdFromFilename(const std::wstring& filename) noexcept {
    // Matches "page_<digits>.txt" (case-insensitive)
    constexpr wchar_t kPrefix[] = L"page_";
    constexpr wchar_t kSuffix[] = L".txt";
    if (filename.size() <= (5 + 4)) {
        return 0;
    }
    const std::wstring lower = ToLowerCopy(filename);
    if (lower.compare(0, 5, kPrefix) != 0 ||
        lower.compare(lower.size() - 4, 4, kSuffix) != 0) {
        return 0;
    }
    const std::wstring digits = lower.substr(5, lower.size() - 9);
    if (digits.empty()) {
        return 0;
    }
    uint64_t id = 0;
    for (wchar_t ch : digits) {
        if (ch < L'0' || ch > L'9') {
            return 0;
        }
        id = id * 10 + static_cast<uint64_t>(ch - L'0');
    }
    return id;
}

std::wstring NotesStore::NormalizeLineEndingsToLf(const std::wstring& text) {
    std::wstring out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\r') {
            out.push_back(L'\n');
            if (i + 1 < text.size() && text[i + 1] == L'\n') {
                ++i;
            }
        } else {
            out.push_back(text[i]);
        }
    }
    return out;
}

std::wstring NotesStore::NormalizeLineEndingsToCrLf(const std::wstring& text) {
    const std::wstring lf = NormalizeLineEndingsToLf(text);
    std::wstring       out;
    out.reserve(lf.size() + lf.size() / 16);
    for (wchar_t ch : lf) {
        if (ch == L'\n') {
            out.push_back(L'\r');
            out.push_back(L'\n');
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

std::wstring NotesStore::ExtractPrimaryHeading(const std::wstring& body) {
    return MarkdownParser::ExtractPrimaryHeading(NormalizeLineEndingsToLf(body));
}

std::wstring NotesStore::NormalizeTitle(const std::wstring& rawTitle, const std::wstring& body) {
    // 1. Explicit non-empty title always takes precedence
    std::wstring single;
    single.reserve(rawTitle.size());
    for (wchar_t ch : rawTitle) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') {
            single.push_back(L' ');
        } else {
            single.push_back(ch);
        }
    }
    std::wstring trimmed = TrimWhitespace(single);
    if (!trimmed.empty()) {
        if (trimmed.size() > 120) {
            trimmed.resize(120);
        }
        return trimmed;
    }

    // 2. Scrape Primary Heading (H1: '# Heading' or Setext '===') by default if present
    const std::wstring lf             = NormalizeLineEndingsToLf(body);
    const std::wstring primaryHeading = MarkdownParser::ExtractPrimaryHeading(lf);
    if (!primaryHeading.empty()) {
        return primaryHeading;
    }

    // 3. Derive fallback title from the first non-empty body line (stripped of Markdown syntax)
    size_t pos = 0;
    while (pos < lf.size()) {
        const size_t nl      = lf.find(L'\n', pos);
        const size_t end     = (nl == std::wstring::npos) ? lf.size() : nl;
        std::wstring rawLine = TrimWhitespace(lf.substr(pos, end - pos));
        if (!rawLine.empty()) {
            std::wstring cleaned = MarkdownParser::StripMarkdownSyntax(rawLine);
            std::wstring chosen  = cleaned.empty() ? rawLine : cleaned;
            if (chosen.size() > 60) {
                chosen.resize(60);
            }
            return chosen;
        }
        if (nl == std::wstring::npos) {
            break;
        }
        pos = nl + 1;
    }

    return L"Untitled Page";
}

std::wstring NotesStore::BuildPreview(const std::wstring& body,
                                      size_t              maxChars,
                                      const std::wstring& excludeTitle) {
    if (maxChars == 0) {
        return {};
    }

    std::wstring cleaned = MarkdownParser::StripMarkdownSyntax(NormalizeLineEndingsToLf(body));

    // Avoid repeating the Primary Heading / title as the first line of the sidebar preview
    if (!excludeTitle.empty() && !cleaned.empty()) {
        const size_t nl        = cleaned.find(L'\n');
        const std::wstring firstLine =
            TrimWhitespace((nl == std::wstring::npos) ? cleaned : cleaned.substr(0, nl));
        if (firstLine == excludeTitle) {
            cleaned = (nl == std::wstring::npos) ? L"" : cleaned.substr(nl + 1);
        }
    }

    std::wstring out;
    out.reserve(std::min(cleaned.size(), maxChars));
    bool prevSpace = true;
    for (wchar_t ch : cleaned) {
        const bool ws = IsSpace(ch);
        if (ws) {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(ch);
            prevSpace = false;
        }
        if (out.size() >= maxChars) {
            break;
        }
    }
    return TrimWhitespace(out);
}

NoteTextStats NotesStore::ComputeTextStats(const std::wstring& text, size_t caretPos) noexcept {
    NoteTextStats stats{};
    const size_t  n       = text.size();
    const size_t  clamped = (caretPos == std::wstring::npos) ? n : std::min(caretPos, n);

    bool inWord = false;
    for (size_t i = 0; i < n; ++i) {
        const wchar_t ch = text[i];
        if (ch != L'\r') {
            ++stats.charCount;
        }

        const bool ws = IsSpace(ch);
        if (!ws && !inWord) {
            ++stats.wordCount;
            inWord = true;
        } else if (ws) {
            inWord = false;
        }

        if (i < clamped) {
            if (ch == L'\n') {
                ++stats.line;
                stats.column = 1;
            } else if (ch == L'\r') {
                if (i + 1 >= n || text[i + 1] != L'\n') {
                    ++stats.line;
                    stats.column = 1;
                }
            } else {
                ++stats.column;
            }
        }
    }
    return stats;
}

std::string NotesStore::SerializeIndex(const std::vector<NotePageMeta>& pages) {
    std::ostringstream oss;
    for (const auto& p : pages) {
        oss << p.id << '\t'
            << (p.pinned ? '1' : '0') << '\t'
            << p.createdUtc << '\t'
            << p.updatedUtc << '\t'
            << p.charCount << '\t'
            << EscapeField(WideToUtf8(p.title)) << '\t'
            << EscapeField(WideToUtf8(p.preview)) << '\n';
    }
    return oss.str();
}

std::vector<NotePageMeta> NotesStore::DeserializeIndex(const std::string& content) {
    std::vector<NotePageMeta> result;
    std::istringstream        iss(content);
    std::string               line;
    std::unordered_set<uint64_t> seenIds;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        // Expect 7 tab-separated columns: id, pinned, createdUtc, updatedUtc, charCount, title, preview
        size_t tabs[6]{};
        size_t start = 0;
        bool   valid = true;
        for (int i = 0; i < 6; ++i) {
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

        NotePageMeta meta{};
        try {
            meta.id         = std::stoull(line.substr(0, tabs[0]));
            meta.pinned     = (line.substr(tabs[0] + 1, tabs[1] - tabs[0] - 1) == "1");
            meta.createdUtc = std::stoll(line.substr(tabs[1] + 1, tabs[2] - tabs[1] - 1));
            meta.updatedUtc = std::stoll(line.substr(tabs[2] + 1, tabs[3] - tabs[2] - 1));
            meta.charCount  = static_cast<uint32_t>(
                std::stoul(line.substr(tabs[3] + 1, tabs[4] - tabs[3] - 1)));
        } catch (...) {
            continue;
        }

        if (meta.id == 0 || !seenIds.insert(meta.id).second) {
            continue;
        }

        meta.title   = TrimWhitespace(Utf8ToWide(UnescapeField(
            line.substr(tabs[4] + 1, tabs[5] - tabs[4] - 1))));
        meta.preview = TrimWhitespace(Utf8ToWide(UnescapeField(line.substr(tabs[5] + 1))));
        if (meta.title.empty()) {
            meta.title = L"Untitled Page";
        }
        result.push_back(std::move(meta));
    }

    return result;
}

int64_t NotesStore::CurrentUtcSeconds() noexcept {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    return FileTimeToUtcSeconds(ft);
}

std::wstring NotesStore::FormatTimestampLabel(int64_t utcSeconds) {
    if (utcSeconds <= 0) {
        return L"";
    }

    const FILETIME utcFt = UtcSecondsToFileTime(utcSeconds);
    FILETIME       localFt{};
    SYSTEMTIME     localSt{};
    if (!FileTimeToLocalFileTime(&utcFt, &localFt) ||
        !FileTimeToSystemTime(&localFt, &localSt)) {
        return L"";
    }

    SYSTEMTIME nowSt{};
    GetLocalTime(&nowSt);

    wchar_t buf[64]{};
    if (localSt.wYear == nowSt.wYear && localSt.wMonth == nowSt.wMonth &&
        localSt.wDay == nowSt.wDay) {
        const WORD     hour12 = (localSt.wHour % 12 == 0) ? 12 : (localSt.wHour % 12);
        const wchar_t* ampm   = (localSt.wHour >= 12) ? L"PM" : L"AM";
        std::swprintf(buf, ARRAYSIZE(buf), L"%u:%02u %ls", hour12, localSt.wMinute, ampm);
        return std::wstring(buf);
    }

    static constexpr const wchar_t* kMonths[12] = {L"Jan", L"Feb", L"Mar", L"Apr",
                                                   L"May", L"Jun", L"Jul", L"Aug",
                                                   L"Sep", L"Oct", L"Nov", L"Dec"};
    const wchar_t* month =
        (localSt.wMonth >= 1 && localSt.wMonth <= 12) ? kMonths[localSt.wMonth - 1] : L"---";
    if (localSt.wYear == nowSt.wYear) {
        std::swprintf(buf, ARRAYSIZE(buf), L"%ls %u", month, localSt.wDay);
    } else {
        std::swprintf(buf, ARRAYSIZE(buf), L"%ls %u, %u", month, localSt.wDay, localSt.wYear);
    }
    return std::wstring(buf);
}

std::wstring NotesStore::IndexFilePath() const {
    return storageDir_ + L"\\index.tsv";
}

std::wstring NotesStore::PageFilePath(uint64_t id) const {
    return storageDir_ + L"\\" + FormatPageFilename(id);
}

std::wstring NotesStore::TrashDirPath() const {
    return storageDir_ + L"\\.trash";
}

std::wstring NotesStore::TrashFilePath(uint64_t id) const {
    return TrashDirPath() + L"\\" + FormatPageFilename(id);
}

void NotesStore::SortPages() noexcept {
    std::sort(pages_.begin(), pages_.end(), [](const NotePageMeta& a, const NotePageMeta& b) {
        if (a.pinned != b.pinned) {
            return a.pinned && !b.pinned;
        }
        if (a.updatedUtc != b.updatedUtc) {
            return a.updatedUtc > b.updatedUtc;
        }
        return a.id > b.id;
    });
}

bool NotesStore::SaveIndex() const {
    if (storageDir_.empty()) {
        return false;
    }
    EnsureDirectoryRecursive(storageDir_);
    return WriteFileAtomicUtf8(IndexFilePath(), SerializeIndex(pages_));
}

bool NotesStore::ReconcileOrphanFiles() {
    if (storageDir_.empty()) {
        return false;
    }

    std::unordered_set<uint64_t> indexed;
    indexed.reserve(pages_.size());
    for (const auto& p : pages_) {
        indexed.insert(p.id);
    }

    WIN32_FIND_DATAW fd{};
    const std::wstring pattern = storageDir_ + L"\\page_*.txt";
    HANDLE             find    = FindFirstFileW(pattern.c_str(), &fd);
    if (find == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool recoveredAny = false;
    do {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            continue;
        }
        const uint64_t id = ParsePageIdFromFilename(fd.cFileName);
        if (id == 0 || indexed.count(id) != 0) {
            continue;
        }

        std::string rawUtf8;
        std::wstring body;
        if (ReadFileUtf8(PageFilePath(id), kMaxPageFileBytes, rawUtf8)) {
            body = NormalizeLineEndingsToLf(Utf8ToWide(rawUtf8));
        }

        NotePageMeta meta{};
        meta.id         = id;
        meta.title      = NormalizeTitle(L"", body);
        meta.preview    = BuildPreview(body, 120, meta.title);
        meta.createdUtc = FileTimeToUtcSeconds(fd.ftCreationTime);
        meta.updatedUtc = FileTimeToUtcSeconds(fd.ftLastWriteTime);
        if (meta.updatedUtc <= 0) {
            meta.updatedUtc = CurrentUtcSeconds();
        }
        if (meta.createdUtc <= 0) {
            meta.createdUtc = meta.updatedUtc;
        }
        meta.pinned    = false;
        meta.charCount = static_cast<uint32_t>(body.size());

        pages_.push_back(std::move(meta));
        indexed.insert(id);
        recoveredAny = true;
    } while (FindNextFileW(find, &fd) != FALSE);

    FindClose(find);
    return recoveredAny;
}

bool NotesStore::Load() {
    pages_.clear();
    nextId_         = 1;
    hasLastDeleted_ = false;
    lastDeleted_    = {};

    if (storageDir_.empty()) {
        return false;
    }

    bool loadedIndex = false;
    std::string indexUtf8;
    if (FileExists(IndexFilePath()) &&
        ReadFileUtf8(IndexFilePath(), kMaxIndexBytes, indexUtf8)) {
        pages_      = DeserializeIndex(indexUtf8);
        loadedIndex = true;
    }

    const bool recovered = ReconcileOrphanFiles();

    for (const auto& p : pages_) {
        if (p.id >= nextId_) {
            nextId_ = p.id + 1;
        }
    }

    SortPages();

    if (recovered) {
        SaveIndex();
    }
    return loadedIndex || recovered;
}

NotePageMeta NotesStore::CreatePage(const std::wstring& rawTitle,
                                    const std::wstring& initialBody) {
    const std::wstring normalizedBody = NormalizeLineEndingsToLf(initialBody);
    const int64_t      now            = CurrentUtcSeconds();

    NotePageMeta meta{};
    meta.id         = nextId_++;
    meta.title      = NormalizeTitle(rawTitle, normalizedBody);
    meta.preview    = BuildPreview(normalizedBody, 120, meta.title);
    meta.createdUtc = now;
    meta.updatedUtc = now;
    meta.pinned     = false;
    meta.charCount  = static_cast<uint32_t>(normalizedBody.size());

    EnsureDirectoryRecursive(storageDir_);
    WriteFileAtomicUtf8(PageFilePath(meta.id), WideToUtf8(normalizedBody));

    pages_.push_back(meta);
    SortPages();
    SaveIndex();
    return meta;
}

std::optional<NotePage> NotesStore::LoadPage(uint64_t id) const {
    const NotePageMeta* meta = FindMeta(id);
    if (meta == nullptr) {
        return std::nullopt;
    }

    NotePage page{};
    page.meta = *meta;

    std::string rawUtf8;
    if (ReadFileUtf8(PageFilePath(id), kMaxPageFileBytes, rawUtf8)) {
        page.body = NormalizeLineEndingsToLf(Utf8ToWide(rawUtf8));
    }
    return page;
}

bool NotesStore::SavePage(uint64_t id, const std::wstring& rawTitle, const std::wstring& rawBody) {
    auto it = std::find_if(
        pages_.begin(), pages_.end(), [id](const NotePageMeta& p) { return p.id == id; });
    if (it == pages_.end()) {
        return false;
    }

    const std::wstring normalizedBody = NormalizeLineEndingsToLf(rawBody);
    if (!WriteFileAtomicUtf8(PageFilePath(id), WideToUtf8(normalizedBody))) {
        return false;
    }

    it->title      = NormalizeTitle(rawTitle, normalizedBody);
    it->preview    = BuildPreview(normalizedBody, 120, it->title);
    it->charCount  = static_cast<uint32_t>(normalizedBody.size());
    it->updatedUtc = CurrentUtcSeconds();

    SortPages();
    return SaveIndex();
}

bool NotesStore::TogglePin(uint64_t id) {
    auto it = std::find_if(
        pages_.begin(), pages_.end(), [id](const NotePageMeta& p) { return p.id == id; });
    if (it == pages_.end()) {
        return false;
    }
    it->pinned = !it->pinned;
    SortPages();
    return SaveIndex();
}

bool NotesStore::DeletePage(uint64_t id) {
    auto it = std::find_if(
        pages_.begin(), pages_.end(), [id](const NotePageMeta& p) { return p.id == id; });
    if (it == pages_.end()) {
        return false;
    }

    lastDeleted_    = *it;
    hasLastDeleted_ = true;

    const std::wstring srcPath = PageFilePath(id);
    if (FileExists(srcPath)) {
        EnsureDirectoryRecursive(TrashDirPath());
        MoveFileExW(srcPath.c_str(), TrashFilePath(id).c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    pages_.erase(it);
    return SaveIndex();
}

std::optional<uint64_t> NotesStore::UndoLastDelete() {
    if (!hasLastDeleted_) {
        return std::nullopt;
    }

    const uint64_t     id        = lastDeleted_.id;
    const std::wstring trashPath = TrashFilePath(id);
    if (FileExists(trashPath)) {
        EnsureDirectoryRecursive(storageDir_);
        MoveFileExW(trashPath.c_str(), PageFilePath(id).c_str(), MOVEFILE_REPLACE_EXISTING);
    }

    pages_.push_back(lastDeleted_);
    if (id >= nextId_) {
        nextId_ = id + 1;
    }
    hasLastDeleted_ = false;
    lastDeleted_    = {};

    SortPages();
    SaveIndex();
    return id;
}

bool NotesStore::CanUndoDelete() const noexcept {
    return hasLastDeleted_;
}

const std::vector<NotePageMeta>& NotesStore::Pages() const noexcept {
    return pages_;
}

const NotePageMeta* NotesStore::FindMeta(uint64_t id) const noexcept {
    for (const auto& p : pages_) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

size_t NotesStore::PageCount() const noexcept {
    return pages_.size();
}

std::vector<NotePageMeta> NotesStore::FilterPages(const std::wstring& query) const {
    const std::wstring trimmed = TrimWhitespace(query);
    if (trimmed.empty()) {
        return pages_;
    }

    const std::wstring        needleLower = ToLowerCopy(trimmed);
    const bool                scanBodies  = (needleLower.size() >= 2);
    std::vector<NotePageMeta> matched;
    matched.reserve(pages_.size());

    for (const auto& p : pages_) {
        if (ContainsCaseInsensitive(p.title, needleLower) ||
            ContainsCaseInsensitive(p.preview, needleLower)) {
            matched.push_back(p);
            continue;
        }

        if (scanBodies) {
            std::string rawUtf8;
            if (ReadFileUtf8(PageFilePath(p.id), kMaxPageFileBytes, rawUtf8)) {
                const std::wstring body = Utf8ToWide(rawUtf8);
                if (ContainsCaseInsensitive(body, needleLower)) {
                    matched.push_back(p);
                }
            }
        }
    }
    return matched;
}

const std::wstring& NotesStore::StorageDir() const noexcept {
    return storageDir_;
}

} // namespace tasknotes::notes
