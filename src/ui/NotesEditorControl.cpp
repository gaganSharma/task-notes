#include "tasknotes/ui/NotesEditorControl.h"

#include "tasknotes/notes/NotesStore.h"

#include <richedit.h>

#include <algorithm>
#include <utility>

namespace tasknotes::ui {

namespace {

constexpr LPARAM kMaxEditorChars = 16 * 1024 * 1024;

using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool RectsEqual(const RECT& a, const RECT& b) noexcept {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

void ApplyUxTheme(HWND hwnd, const wchar_t* themeName) noexcept {
    if (hwnd == nullptr || !IsWindow(hwnd)) {
        return;
    }
    HMODULE uxtheme = GetModuleHandleW(L"uxtheme.dll");
    if (uxtheme == nullptr) {
        uxtheme = LoadLibraryW(L"uxtheme.dll");
    }
    if (uxtheme == nullptr) {
        return;
    }
    FARPROC raw = GetProcAddress(uxtheme, "SetWindowTheme");
    auto    fn  = reinterpret_cast<SetWindowThemeFn>(reinterpret_cast<void*>(raw));
    if (fn != nullptr) {
        fn(hwnd, themeName, nullptr);
    }
}

HFONT CreateEditorFont(int pointSize, int dpi, bool monospace) {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    LOGFONTW  lf{};
    lf.lfHeight         = -((pointSize * effectiveDpi + 36) / 72);
    lf.lfWeight         = FW_NORMAL;
    lf.lfCharSet        = DEFAULT_CHARSET;
    lf.lfOutPrecision   = OUT_DEFAULT_PRECIS;
    lf.lfClipPrecision  = CLIP_DEFAULT_PRECIS;
    lf.lfQuality        = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = monospace ? (FIXED_PITCH | FF_MODERN) : (DEFAULT_PITCH | FF_DONTCARE);
    lstrcpynW(lf.lfFaceName, monospace ? L"Consolas" : L"Segoe UI", LF_FACESIZE);
    return CreateFontIndirectW(&lf);
}

struct ScopedSuppress {
    int& depth;
    explicit ScopedSuppress(int& d) noexcept : depth(d) { ++depth; }
    ~ScopedSuppress() noexcept { --depth; }
};

} // namespace

NotesEditorControl::~NotesEditorControl() {
    Shutdown();
}

bool NotesEditorControl::Initialize(HWND             parentHwnd,
                                    HINSTANCE        instance,
                                    UINT             controlId,
                                    ShortcutCallback onShortcut) {
    Shutdown();
    parentHwnd_ = parentHwnd;
    instance_   = instance;
    controlId_  = controlId;
    onShortcut_ = std::move(onShortcut);

    if (parentHwnd_ == nullptr || !IsWindow(parentHwnd_)) {
        return false;
    }

    richEditModule_ = LoadLibraryW(L"msftedit.dll");
    usingRichEdit_  = (richEditModule_ != nullptr);

    if (!CreateNativeControl(wordWrap_)) {
        if (usingRichEdit_) {
            // Fall back cleanly to classic multiline EDIT if MSFTEDIT creation fails.
            usingRichEdit_ = false;
            if (!CreateNativeControl(wordWrap_)) {
                Shutdown();
                return false;
            }
        } else {
            Shutdown();
            return false;
        }
    }

    ApplyFont(fontPointSize_, constants::kBaseDpi, fontMonospace_);
    ApplyTheme(theme_, bgColor_, textColor_);
    return true;
}

void NotesEditorControl::Shutdown() noexcept {
    DestroyNativeControl();
    DestroyFont();
    DestroyBrush();
    if (richEditModule_ != nullptr) {
        FreeLibrary(richEditModule_);
        richEditModule_ = nullptr;
    }
    usingRichEdit_ = false;
    parentHwnd_    = nullptr;
    visible_       = false;
    lastBounds_    = {0, 0, 0, 0};
}

bool NotesEditorControl::CreateNativeControl(bool wordWrap) {
    DestroyNativeControl();
    wordWrap_ = wordWrap;

    DWORD style = WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL |
                  ES_NOHIDESEL;
    if (usingRichEdit_ || !wordWrap) {
        style |= WS_HSCROLL | ES_AUTOHSCROLL;
    }

    const wchar_t* className = usingRichEdit_ ? MSFTEDIT_CLASS : L"EDIT";
    hwnd_                    = CreateWindowExW(0,
                                               className,
                                               L"",
                                               style,
                                               0,
                                               0,
                                               100,
                                               100,
                                               parentHwnd_,
                                               reinterpret_cast<HMENU>(static_cast<UINT_PTR>(controlId_)),
                                               instance_,
                                               nullptr);
    if (hwnd_ == nullptr) {
        return false;
    }

    ScopedSuppress guard(suppressDepth_);
    if (usingRichEdit_) {
        SendMessageW(hwnd_,
                     EM_SETTEXTMODE,
                     TM_PLAINTEXT | TM_MULTILEVELUNDO | TM_MULTICODEPAGE,
                     0);
        SendMessageW(hwnd_, EM_SETUNDOLIMIT, 100, 0);
        SendMessageW(hwnd_, EM_EXLIMITTEXT, 0, kMaxEditorChars);
        SendMessageW(hwnd_, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
        SendMessageW(hwnd_, EM_SETTARGETDEVICE, 0, wordWrap ? 0 : 1);
    } else {
        SendMessageW(hwnd_, EM_SETLIMITTEXT, static_cast<WPARAM>(kMaxEditorChars), 0);
    }

    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    origProc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(hwnd_,
                          GWLP_WNDPROC,
                          reinterpret_cast<LONG_PTR>(&NotesEditorControl::SubclassProc)));

    lastAppliedFont_ = nullptr;
    lastBounds_      = {0, 0, 0, 0};
    visible_         = false;
    return true;
}

void NotesEditorControl::DestroyNativeControl() noexcept {
    if (hwnd_ != nullptr && IsWindow(hwnd_)) {
        if (origProc_ != nullptr) {
            SetWindowLongPtrW(hwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origProc_));
            origProc_ = nullptr;
        }
        DestroyWindow(hwnd_);
    }
    hwnd_            = nullptr;
    origProc_        = nullptr;
    lastAppliedFont_ = nullptr;
}

bool NotesEditorControl::IsCreated() const noexcept {
    return hwnd_ != nullptr && IsWindow(hwnd_) != FALSE;
}

bool NotesEditorControl::IsRichEdit() const noexcept {
    return usingRichEdit_;
}

HWND NotesEditorControl::GetHwnd() const noexcept {
    return hwnd_;
}

void NotesEditorControl::SetText(const std::wstring& lfText) {
    if (!IsCreated()) {
        return;
    }

    ScopedSuppress     guard(suppressDepth_);
    const std::wstring crlf = notes::NotesStore::NormalizeLineEndingsToCrLf(lfText);
    SetWindowTextW(hwnd_, crlf.c_str());

    if (usingRichEdit_) {
        ApplyCharColor();
        SendMessageW(hwnd_, EM_EMPTYUNDOBUFFER, 0, 0);
    }
    SendMessageW(hwnd_, EM_SETMODIFY, FALSE, 0);
    SendMessageW(hwnd_, EM_SETSEL, 0, 0);
    SendMessageW(hwnd_, EM_SCROLLCARET, 0, 0);
}

std::wstring NotesEditorControl::GetText() const {
    if (!IsCreated()) {
        return {};
    }

    const int len = GetWindowTextLengthW(hwnd_);
    if (len <= 0) {
        return {};
    }

    std::wstring buf(static_cast<size_t>(len + 1), L'\0');
    const int    copied = GetWindowTextW(hwnd_, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(std::max(0, copied)));
    return notes::NotesStore::NormalizeLineEndingsToLf(buf);
}

void NotesEditorControl::ApplyScrollbarTheme(model::SystemTheme theme) const {
    ApplyUxTheme(hwnd_,
                 (theme == model::SystemTheme::Dark) ? L"DarkMode_Explorer" : L"Explorer");
}

void NotesEditorControl::ApplyCharColor() const {
    if (!IsCreated() || !usingRichEdit_) {
        return;
    }
    CHARFORMAT2W cf{};
    cf.cbSize      = sizeof(CHARFORMAT2W);
    cf.dwMask      = CFM_COLOR;
    cf.dwEffects   = 0;
    cf.crTextColor = textColor_;
    SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&cf));
    SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&cf));
}

void NotesEditorControl::ApplyInnerMargins() const {
    if (!IsCreated()) {
        return;
    }
    const int dpi  = (fontDpi_ > 0) ? fontDpi_ : constants::kBaseDpi;
    const int padX = ScaleByDpi(8, dpi);
    SendMessageW(hwnd_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(padX, padX));
}

void NotesEditorControl::ApplyTheme(model::SystemTheme theme,
                                    COLORREF           bgColor,
                                    COLORREF           textColor) {
    theme_     = theme;
    bgColor_   = bgColor;
    textColor_ = textColor;

    DestroyBrush();
    bgBrush_ = CreateSolidBrush(bgColor_);

    if (!IsCreated()) {
        return;
    }

    ScopedSuppress guard(suppressDepth_);
    ApplyScrollbarTheme(theme_);
    if (usingRichEdit_) {
        SendMessageW(hwnd_, EM_SETBKGNDCOLOR, 0, static_cast<LPARAM>(bgColor_));
        ApplyCharColor();
    }
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void NotesEditorControl::ApplyFont(int pointSize, int dpi, bool monospace) {
    const int clampedPt = std::clamp<int>(
        pointSize, constants::kMinNotesFontPt, constants::kMaxNotesFontPt);
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;

    if (font_ == nullptr || fontPointSize_ != clampedPt || fontDpi_ != effectiveDpi ||
        fontMonospace_ != monospace) {
        DestroyFont();
        font_          = CreateEditorFont(clampedPt, effectiveDpi, monospace);
        fontPointSize_ = clampedPt;
        fontDpi_       = effectiveDpi;
        fontMonospace_ = monospace;
    }

    if (IsCreated() && font_ != nullptr && lastAppliedFont_ != font_) {
        ScopedSuppress guard(suppressDepth_);
        SendMessageW(hwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        lastAppliedFont_ = font_;
        ApplyCharColor();
        ApplyInnerMargins();
    }
}

void NotesEditorControl::SetWordWrap(bool wrap) {
    if (wordWrap_ == wrap && IsCreated()) {
        return;
    }
    wordWrap_ = wrap;
    if (!IsCreated()) {
        return;
    }

    if (usingRichEdit_) {
        ScopedSuppress guard(suppressDepth_);
        SendMessageW(hwnd_, EM_SETTARGETDEVICE, 0, wrap ? 0 : 1);
        InvalidateRect(hwnd_, nullptr, TRUE);
        return;
    }

    // Classic EDIT fallback requires recreating the window to toggle ES_AUTOHSCROLL.
    const std::wstring savedText   = GetText();
    const bool         wasVisible  = visible_;
    const RECT         savedBounds = lastBounds_;
    DWORD              selStart    = 0;
    DWORD              selEnd      = 0;
    SendMessageW(hwnd_,
                 EM_GETSEL,
                 reinterpret_cast<WPARAM>(&selStart),
                 reinterpret_cast<LPARAM>(&selEnd));

    if (CreateNativeControl(wrap)) {
        ApplyFont(fontPointSize_, (fontDpi_ > 0) ? fontDpi_ : constants::kBaseDpi, fontMonospace_);
        ApplyTheme(theme_, bgColor_, textColor_);
        SetText(savedText);
        SendMessageW(hwnd_, EM_SETSEL, selStart, selEnd);
        SetBounds(savedBounds);
        SetVisible(wasVisible);
    }
}

void NotesEditorControl::SetBounds(const RECT& rect) {
    if (!IsCreated()) {
        return;
    }
    if (RectsEqual(lastBounds_, rect)) {
        return;
    }
    SetWindowPos(hwnd_,
                 nullptr,
                 rect.left,
                 rect.top,
                 std::max<int>(20, rect.right - rect.left),
                 std::max<int>(20, rect.bottom - rect.top),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    lastBounds_ = rect;
}

void NotesEditorControl::SetVisible(bool visible) {
    if (!IsCreated()) {
        visible_ = false;
        return;
    }
    if (visible_ == visible) {
        return;
    }
    ShowWindow(hwnd_, visible ? SW_SHOW : SW_HIDE);
    visible_ = visible;
}

void NotesEditorControl::Focus() const {
    if (IsCreated() && visible_) {
        SetFocus(hwnd_);
    }
}

bool NotesEditorControl::IsSuppressingNotifications() const noexcept {
    return suppressDepth_ > 0;
}

notes::NoteTextStats NotesEditorControl::QueryTextStats() const {
    notes::NoteTextStats stats{};
    if (!IsCreated()) {
        return stats;
    }

    const std::wstring text = GetText();
    stats                   = notes::NotesStore::ComputeTextStats(text, 0);

    DWORD selStart = 0;
    DWORD selEnd   = 0;
    SendMessageW(hwnd_,
                 EM_GETSEL,
                 reinterpret_cast<WPARAM>(&selStart),
                 reinterpret_cast<LPARAM>(&selEnd));

    const LRESULT lineIdx =
        SendMessageW(hwnd_, EM_LINEFROMCHAR, static_cast<WPARAM>(selEnd), 0);
    const LRESULT lineStart =
        SendMessageW(hwnd_, EM_LINEINDEX, static_cast<WPARAM>(lineIdx), 0);
    if (lineIdx >= 0 && lineStart >= 0) {
        stats.line   = static_cast<size_t>(lineIdx) + 1;
        stats.column = (static_cast<LRESULT>(selEnd) >= lineStart)
                           ? static_cast<size_t>(static_cast<LRESULT>(selEnd) - lineStart) + 1
                           : 1;
    }
    return stats;
}

HBRUSH NotesEditorControl::GetBackgroundBrush() const noexcept {
    return bgBrush_;
}

COLORREF NotesEditorControl::GetBackgroundColor() const noexcept {
    return bgColor_;
}

COLORREF NotesEditorControl::GetTextColor() const noexcept {
    return textColor_;
}

void NotesEditorControl::DestroyFont() noexcept {
    if (font_ != nullptr) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    lastAppliedFont_ = nullptr;
}

void NotesEditorControl::DestroyBrush() noexcept {
    if (bgBrush_ != nullptr) {
        DeleteObject(bgBrush_);
        bgBrush_ = nullptr;
    }
}

LRESULT CALLBACK NotesEditorControl::SubclassProc(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam) {
    auto* self = reinterpret_cast<NotesEditorControl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self != nullptr) {
        return self->HandleSubclassMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT NotesEditorControl::HandleSubclassMessage(HWND   hwnd,
                                                  UINT   msg,
                                                  WPARAM wParam,
                                                  LPARAM lParam) {
    const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool altDown  = (GetKeyState(VK_MENU) & 0x8000) != 0;

    if (msg == WM_KEYDOWN) {
        if (ctrlDown && !altDown) {
            if (wParam == 'S') {
                if (onShortcut_) onShortcut_(EditorShortcut::Save);
                return 0;
            }
            if (wParam == 'N') {
                if (onShortcut_) onShortcut_(EditorShortcut::NewPage);
                return 0;
            }
            if (wParam == 'F') {
                if (onShortcut_) onShortcut_(EditorShortcut::FocusSearch);
                return 0;
            }
            if (wParam == VK_OEM_5) { // Ctrl+\ toggles pages sidebar
                if (onShortcut_) onShortcut_(EditorShortcut::ToggleSidebar);
                return 0;
            }
            if (wParam == 'A' && !usingRichEdit_) {
                SendMessageW(hwnd, EM_SETSEL, 0, -1);
                return 0;
            }
        } else if (!ctrlDown && !altDown && wParam == VK_TAB) {
            // Insert 4 spaces for clean plain-text Notepad indentation (undoable)
            SendMessageW(hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"    "));
            return 0;
        }
    } else if (msg == WM_CHAR) {
        // Swallow control characters for handled shortcuts to avoid system beep
        if (wParam == 0x13 || wParam == 0x0E || wParam == 0x06 || wParam == 0x1C ||
            wParam == VK_TAB) {
            return 0;
        }
        if (!usingRichEdit_ && wParam == 0x01) {
            return 0;
        }
    }

    if (origProc_ != nullptr) {
        return CallWindowProcW(origProc_, hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace tasknotes::ui
