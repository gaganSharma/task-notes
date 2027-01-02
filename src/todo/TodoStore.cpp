#include "tasknotes/todo/TodoStore.h"

#include "tasknotes/core/Platform.h"

#include <algorithm>
#include <sstream>

namespace tasknotes::todo {

namespace {

bool IsSpace(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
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
    const int needed = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), needed);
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

void EnsureParentDirectory(const std::wstring& filePath) {
    const size_t slash = filePath.find_last_of(L"\\/");
    if (slash == std::wstring::npos || slash == 0) {
        return;
    }
    const std::wstring dir = filePath.substr(0, slash);
    CreateDirectoryW(dir.c_str(), nullptr);
}

bool FileExists(const std::wstring& path) noexcept {
    if (path.empty()) {
        return false;
    }
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
}

} // namespace

TodoStore::TodoStore(std::wstring storagePath, std::wstring legacyImportPath) {
    const bool useDefault = storagePath.empty();
    storagePath_          = useDefault ? ResolveDefaultStoragePath() : std::move(storagePath);
    if (!legacyImportPath.empty()) {
        legacyImportPath_ = std::move(legacyImportPath);
    } else if (useDefault) {
        legacyImportPath_ = ResolveLegacyNetSpeedPath();
    }
}

std::wstring TodoStore::ResolveDefaultStoragePath() {
    wchar_t     buf[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\TaskNotes\\todos.tsv";
    }
    return L"todos.tsv";
}

std::wstring TodoStore::ResolveLegacyNetSpeedPath() {
    wchar_t     buf[MAX_PATH]{};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (len > 0 && len < MAX_PATH) {
        return std::wstring(buf, len) + L"\\NetSpeedTaskbar\\todos.tsv";
    }
    return {};
}

std::wstring TodoStore::TrimWhitespace(const std::wstring& text) {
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

std::wstring TodoStore::NormalizeLineEndings(const std::wstring& text) {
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

std::string TodoStore::Serialize(const std::vector<TodoItem>& items) {
    std::ostringstream oss;
    for (const auto& item : items) {
        oss << item.id << '\t' << (item.completed ? '1' : '0') << '\t'
            << EscapeField(WideToUtf8(item.text));
        if (item.dailyScheduleId != 0) {
            oss << '\t' << item.dailyScheduleId;
        }
        oss << '\n';
    }
    return oss.str();
}

std::vector<TodoItem> TodoStore::Deserialize(const std::string& content) {
    std::vector<TodoItem> result;
    std::istringstream    iss(content);
    std::string           line;
    uint64_t              fallbackId = 1;

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }

        const size_t tab1 = line.find('\t');
        if (tab1 == std::string::npos) {
            continue;
        }
        const size_t tab2 = line.find('\t', tab1 + 1);
        if (tab2 == std::string::npos) {
            continue;
        }

        TodoItem item{};
        try {
            item.id = std::stoull(line.substr(0, tab1));
        } catch (...) {
            item.id = fallbackId++;
        }
        if (item.id == 0) {
            item.id = fallbackId++;
        }

        const std::string doneStr = line.substr(tab1 + 1, tab2 - tab1 - 1);
        item.completed            = (doneStr == "1");
        const size_t tab3         = line.find('\t', tab2 + 1);
        if (tab3 == std::string::npos) {
            item.text = NormalizeLineEndings(
                TrimWhitespace(Utf8ToWide(UnescapeField(line.substr(tab2 + 1)))));
            item.dailyScheduleId = 0;
        } else {
            item.text = NormalizeLineEndings(TrimWhitespace(
                Utf8ToWide(UnescapeField(line.substr(tab2 + 1, tab3 - tab2 - 1)))));
            try {
                item.dailyScheduleId = std::stoull(line.substr(tab3 + 1));
            } catch (...) {
                item.dailyScheduleId = 0;
            }
        }

        if (!item.text.empty()) {
            result.push_back(std::move(item));
        }
    }
    return result;
}

bool TodoStore::LoadFromFile(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(),
                              GENERIC_READ,
                              FILE_SHARE_READ,
                              nullptr,
                              OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > (4LL * 1024 * 1024)) {
        CloseHandle(file);
        return size.QuadPart == 0;
    }

    std::string content(static_cast<size_t>(size.QuadPart), '\0');
    DWORD       bytesRead = 0;
    const BOOL  ok =
        ReadFile(file, content.data(), static_cast<DWORD>(content.size()), &bytesRead, nullptr);
    CloseHandle(file);

    if (!ok) {
        return false;
    }

    content.resize(bytesRead);
    items_ = Deserialize(content);

    for (const auto& item : items_) {
        if (item.id >= nextId_) {
            nextId_ = item.id + 1;
        }
    }
    return true;
}

bool TodoStore::Load() {
    items_.clear();
    nextId_ = 1;

    if (storagePath_.empty()) {
        return false;
    }

    if (FileExists(storagePath_)) {
        return LoadFromFile(storagePath_);
    }

    // One-time automatic migration from legacy NetSpeedTaskbar v1.6.0 todos.tsv if present.
    if (!legacyImportPath_.empty() && legacyImportPath_ != storagePath_ &&
        FileExists(legacyImportPath_)) {
        if (LoadFromFile(legacyImportPath_)) {
            Save();
            return true;
        }
    }

    return false;
}

bool TodoStore::Save() const {
    if (storagePath_.empty()) {
        return false;
    }

    EnsureParentDirectory(storagePath_);

    const std::string data = Serialize(items_);
    HANDLE            file = CreateFileW(storagePath_.c_str(),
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
    CloseHandle(file);
    return ok && (written == data.size());
}

uint64_t TodoStore::AddTask(const std::wstring& rawText) {
    const std::wstring trimmed = NormalizeLineEndings(TrimWhitespace(rawText));
    if (trimmed.empty()) {
        return 0;
    }

    TodoItem item{};
    item.id              = nextId_++;
    item.text            = trimmed;
    item.completed       = false;
    item.dailyScheduleId = 0;

    items_.insert(items_.begin(), std::move(item));
    Save();
    return items_.front().id;
}

uint64_t TodoStore::UpsertDailyTask(uint64_t            scheduleId,
                                    const std::wstring& rawText,
                                    bool                resetToUncompleted) {
    if (scheduleId == 0) {
        return AddTask(rawText);
    }
    const std::wstring trimmed = NormalizeLineEndings(TrimWhitespace(rawText));
    if (trimmed.empty()) {
        return 0;
    }

    const auto it = std::find_if(items_.begin(), items_.end(), [scheduleId](const TodoItem& item) {
        return item.dailyScheduleId == scheduleId;
    });
    if (it != items_.end()) {
        TodoItem updated = std::move(*it);
        items_.erase(it);
        updated.text = trimmed;
        if (resetToUncompleted) {
            updated.completed = false;
        }
        items_.insert(items_.begin(), std::move(updated));
        Save();
        return items_.front().id;
    }

    TodoItem item{};
    item.id              = nextId_++;
    item.text            = trimmed;
    item.completed       = false;
    item.dailyScheduleId = scheduleId;

    items_.insert(items_.begin(), std::move(item));
    Save();
    return items_.front().id;
}

bool TodoStore::UnlinkDailyScheduleId(uint64_t scheduleId) {
    if (scheduleId == 0) {
        return false;
    }
    bool changed = false;
    for (auto& item : items_) {
        if (item.dailyScheduleId == scheduleId) {
            item.dailyScheduleId = 0;
            changed              = true;
        }
    }
    if (changed) {
        Save();
    }
    return changed;
}

bool TodoStore::ToggleTask(uint64_t id) {
    for (auto& item : items_) {
        if (item.id == id) {
            item.completed = !item.completed;
            Save();
            return true;
        }
    }
    return false;
}

bool TodoStore::DeleteTask(uint64_t id) {
    const auto it = std::find_if(
        items_.begin(), items_.end(), [id](const TodoItem& item) { return item.id == id; });
    if (it == items_.end()) {
        return false;
    }
    items_.erase(it);
    Save();
    return true;
}

size_t TodoStore::ClearCompleted() {
    const size_t before = items_.size();
    items_.erase(std::remove_if(items_.begin(),
                                items_.end(),
                                [](const TodoItem& item) { return item.completed; }),
                 items_.end());
    const size_t removed = before - items_.size();
    if (removed > 0) {
        Save();
    }
    return removed;
}

const std::vector<TodoItem>& TodoStore::Items() const noexcept {
    return items_;
}

const TodoItem* TodoStore::FindById(uint64_t id) const noexcept {
    for (const auto& item : items_) {
        if (item.id == id) {
            return &item;
        }
    }
    return nullptr;
}

const TodoItem* TodoStore::FindByDailyScheduleId(uint64_t scheduleId) const noexcept {
    if (scheduleId == 0) {
        return nullptr;
    }
    for (const auto& item : items_) {
        if (item.dailyScheduleId == scheduleId) {
            return &item;
        }
    }
    return nullptr;
}

size_t TodoStore::PendingCount() const noexcept {
    size_t count = 0;
    for (const auto& item : items_) {
        if (!item.completed) {
            ++count;
        }
    }
    return count;
}

size_t TodoStore::CompletedCount() const noexcept {
    return items_.size() - PendingCount();
}

} // namespace tasknotes::todo
