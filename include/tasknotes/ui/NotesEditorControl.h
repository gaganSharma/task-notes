#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"
#include "tasknotes/model/Types.h"
#include "tasknotes/notes/NoteTypes.h"

#include <cstdint>
#include <functional>
#include <string>

namespace tasknotes::ui {

enum class EditorShortcut {
    None = 0,
    Save,
    NewPage,
    FocusSearch
};

// Reusable native Win32 plain-text Notepad editor control.
// Loads OS built-in msftedit.dll (MSFTEDIT_CLASS, RichEdit 4.1+) in TM_PLAINTEXT | TM_MULTILEVELUNDO
// mode for multi-level Undo/Redo, proper Ctrl+Backspace, and instant word-wrap toggling, with
// graceful fallback to classic multiline EDIT if msftedit.dll is unavailable.
class NotesEditorControl {
public:
    using ShortcutCallback = std::function<void(EditorShortcut)>;

    NotesEditorControl() = default;
    ~NotesEditorControl();

    NotesEditorControl(const NotesEditorControl&) = delete;
    NotesEditorControl& operator=(const NotesEditorControl&) = delete;

    bool Initialize(HWND             parentHwnd,
                    HINSTANCE        instance,
                    UINT             controlId,
                    ShortcutCallback onShortcut = {});
    void Shutdown() noexcept;

    bool IsCreated() const noexcept;
    bool IsRichEdit() const noexcept;
    HWND GetHwnd() const noexcept;

    // Text accessors (always normalized to LF '\n' externally).
    void         SetText(const std::wstring& lfText);
    std::wstring GetText() const;

    // Visual & behavior configuration.
    void ApplyTheme(model::SystemTheme theme, COLORREF bgColor, COLORREF textColor);
    void ApplyFont(int pointSize, int dpi, bool monospace);
    void SetWordWrap(bool wrap);
    void SetMarkdownEnabled(bool enabled);
    bool IsMarkdownEnabled() const noexcept;
    void RefreshMarkdownFormatting(bool immediate = false);
    void SetBounds(const RECT& rect);
    void SetVisible(bool visible);
    void Focus() const;

    // Returns true while programmatic SetText/ApplyTheme is running (suppresses dirty EN_CHANGE).
    bool IsSuppressingNotifications() const noexcept;

    // Computes caret Line/Col plus word and character counts.
    notes::NoteTextStats QueryTextStats() const;

    // Background brush for WM_CTLCOLOREDIT when running on classic EDIT fallback.
    HBRUSH   GetBackgroundBrush() const noexcept;
    COLORREF GetBackgroundColor() const noexcept;
    COLORREF GetTextColor() const noexcept;

private:
    bool CreateNativeControl(bool wordWrap);
    void DestroyNativeControl() noexcept;
    void ApplyScrollbarTheme(model::SystemTheme theme) const;
    void ApplyCharColor() const;
    void ApplyInnerMargins() const;
    void ApplyMarkdownFormatting();
    void CancelMarkdownTimer() noexcept;
    void ApplyInlineShortcut(const std::wstring& marker);
    void ApplyHeadingShortcut(int level);
    void DestroyFont() noexcept;
    void DestroyBrush() noexcept;

    static LRESULT CALLBACK SubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT                 HandleSubclassMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND             parentHwnd_       = nullptr;
    HINSTANCE        instance_         = nullptr;
    UINT             controlId_        = 0;
    ShortcutCallback onShortcut_{};

    HMODULE richEditModule_ = nullptr;
    bool    usingRichEdit_  = false;
    HWND    hwnd_           = nullptr;
    WNDPROC origProc_       = nullptr;
    void*   textDoc_        = nullptr; // ITextDocument* acquired via EM_GETOLEINTERFACE

    HFONT    font_                 = nullptr;
    int      fontPointSize_        = constants::kDefaultNotesFontPt;
    int      fontDpi_              = 0;
    bool     fontMonospace_        = false;
    bool     wordWrap_             = true;
    bool     markdownEnabled_      = false;
    bool     markdownTimerActive_  = false;
    bool     visible_              = false;
    RECT     lastBounds_           = {0, 0, 0, 0};
    HFONT    lastAppliedFont_      = nullptr;

    model::SystemTheme theme_     = model::SystemTheme::Dark;
    COLORREF           bgColor_   = RGB(38, 38, 42);
    COLORREF           textColor_ = RGB(246, 246, 248);
    HBRUSH             bgBrush_   = nullptr;

    int suppressDepth_ = 0;
};

} // namespace tasknotes::ui
