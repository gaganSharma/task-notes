#include "tasknotes/ui/NotesEditorControl.h"

#include "tasknotes/notes/MarkdownParser.h"
#include "tasknotes/notes/NotesStore.h"

#include <richedit.h>
#include <richole.h>
#include <tom.h>

#include <algorithm>
#include <utility>

namespace tasknotes::ui {

namespace {

constexpr LPARAM   kMaxEditorChars         = 16 * 1024 * 1024;
constexpr UINT_PTR kTimerMarkdownDebounce  = 301;
constexpr UINT     kMarkdownDebounceMs     = 110;
constexpr size_t   kImmediateStyleMaxChars = 16384;

// Inline IID_ITextDocument ({8CC497C0-A1DF-11CE-8098-00AA0047BE5D}) to keep zero extra link libs.
constexpr GUID kIidTextDocument = {
    0x8CC497C0, 0xA1DF, 0x11CE, {0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D}};

struct MarkdownColors {
    COLORREF heading1    = RGB(122, 214, 255);
    COLORREF heading2    = RGB(158, 224, 255);
    COLORREF heading3    = RGB(214, 238, 255);
    COLORREF codeFg      = RGB(242, 184, 128);
    COLORREF codeBg      = RGB(48, 48, 54);
    COLORREF linkColor   = RGB(96, 205, 255);
    COLORREF quoteColor  = RGB(178, 186, 198);
    COLORREF listMarker  = RGB(96, 205, 255);
    COLORREF taskChecked = RGB(108, 203, 95);
    COLORREF mutedDone   = RGB(136, 138, 146);
    COLORREF syntaxMuted = RGB(116, 120, 130);
};

MarkdownColors GetMarkdownColors(model::SystemTheme theme) noexcept {
    if (theme == model::SystemTheme::Light) {
        MarkdownColors c{};
        c.heading1    = RGB(0, 90, 170);
        c.heading2    = RGB(0, 108, 196);
        c.heading3    = RGB(36, 82, 136);
        c.codeFg      = RGB(168, 52, 24);
        c.codeBg      = RGB(238, 241, 246);
        c.linkColor   = RGB(0, 103, 192);
        c.quoteColor  = RGB(92, 98, 108);
        c.listMarker  = RGB(0, 103, 192);
        c.taskChecked = RGB(16, 124, 65);
        c.mutedDone   = RGB(132, 136, 144);
        c.syntaxMuted = RGB(152, 158, 168);
        return c;
    }
    return MarkdownColors{};
}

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
        const WPARAM textMode =
            (markdownEnabled_ ? TM_RICHTEXT : TM_PLAINTEXT) | TM_MULTILEVELUNDO | TM_MULTICODEPAGE;
        SendMessageW(hwnd_, EM_SETTEXTMODE, textMode, 0);
        SendMessageW(hwnd_, EM_SETUNDOLIMIT, 100, 0);
        SendMessageW(hwnd_, EM_EXLIMITTEXT, 0, kMaxEditorChars);
        SendMessageW(hwnd_, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
        SendMessageW(hwnd_, EM_SETTARGETDEVICE, 0, wordWrap ? 0 : 1);

        IRichEditOle* ole = nullptr;
        if (SendMessageW(hwnd_, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(&ole)) != 0 &&
            ole != nullptr) {
            ITextDocument* doc = nullptr;
            if (SUCCEEDED(ole->QueryInterface(kIidTextDocument, reinterpret_cast<void**>(&doc))) &&
                doc != nullptr) {
                textDoc_ = doc;
            }
            ole->Release();
        }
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
    CancelMarkdownTimer();
    if (textDoc_ != nullptr) {
        static_cast<ITextDocument*>(textDoc_)->Release();
        textDoc_ = nullptr;
    }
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

    CancelMarkdownTimer();
    ScopedSuppress     guard(suppressDepth_);
    const std::wstring crlf = notes::NotesStore::NormalizeLineEndingsToCrLf(lfText);
    SetWindowTextW(hwnd_, crlf.c_str());

    if (usingRichEdit_) {
        ApplyCharColor();
        if (markdownEnabled_) {
            ApplyMarkdownFormatting();
        }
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
        if (markdownEnabled_) {
            ApplyMarkdownFormatting();
        }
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
        if (markdownEnabled_ && usingRichEdit_) {
            ApplyMarkdownFormatting();
        }
    }
}

void NotesEditorControl::SetMarkdownEnabled(bool enabled) {
    if (markdownEnabled_ == enabled) {
        return;
    }
    markdownEnabled_ = enabled;
    if (!IsCreated() || !usingRichEdit_) {
        return;
    }

    // EM_SETTEXTMODE requires an empty RichEdit control, so recreate cleanly preserving text/selection.
    const std::wstring savedText   = GetText();
    const bool         wasVisible  = visible_;
    const RECT         savedBounds = lastBounds_;
    CHARRANGE          savedSel{};
    SendMessageW(hwnd_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&savedSel));

    if (CreateNativeControl(wordWrap_)) {
        ApplyFont(fontPointSize_, (fontDpi_ > 0) ? fontDpi_ : constants::kBaseDpi, fontMonospace_);
        ApplyTheme(theme_, bgColor_, textColor_);
        SetText(savedText);
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&savedSel));
        SetBounds(savedBounds);
        SetVisible(wasVisible);
    }
}

bool NotesEditorControl::IsMarkdownEnabled() const noexcept {
    return markdownEnabled_;
}

void NotesEditorControl::CancelMarkdownTimer() noexcept {
    if (markdownTimerActive_ && hwnd_ != nullptr && IsWindow(hwnd_)) {
        KillTimer(hwnd_, kTimerMarkdownDebounce);
    }
    markdownTimerActive_ = false;
}

void NotesEditorControl::RefreshMarkdownFormatting(bool immediate) {
    if (!IsCreated() || !usingRichEdit_ || !markdownEnabled_) {
        return;
    }
    const int len = GetWindowTextLengthW(hwnd_);
    if (immediate || len <= static_cast<int>(kImmediateStyleMaxChars)) {
        CancelMarkdownTimer();
        ApplyMarkdownFormatting();
        return;
    }
    if (SetTimer(hwnd_, kTimerMarkdownDebounce, kMarkdownDebounceMs, nullptr) != 0) {
        markdownTimerActive_ = true;
    }
}

void NotesEditorControl::ApplyMarkdownFormatting() {
    if (!IsCreated() || !usingRichEdit_ || !markdownEnabled_) {
        return;
    }

    const std::wstring text  = GetText();
    const auto         spans = notes::MarkdownParser::Parse(text);

    ScopedSuppress guard(suppressDepth_);
    const LRESULT  prevMask = SendMessageW(hwnd_, EM_SETEVENTMASK, 0, 0);

    CHARRANGE savedSel{};
    SendMessageW(hwnd_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&savedSel));
    POINT savedScroll{};
    SendMessageW(hwnd_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&savedScroll));

    auto* doc         = static_cast<ITextDocument*>(textDoc_);
    long  freezeCount = 0;
    if (doc != nullptr) {
        doc->Freeze(&freezeCount);
        doc->Undo(tomSuspend, nullptr);
    } else {
        SendMessageW(hwnd_, WM_SETREDRAW, FALSE, 0);
    }

    // Query RichEdit's DPI-calibrated default character height
    CHARFORMAT2W defCf{};
    defCf.cbSize = sizeof(CHARFORMAT2W);
    SendMessageW(hwnd_, EM_GETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&defCf));
    const LONG baseHeight = (defCf.yHeight > 0) ? defCf.yHeight : (fontPointSize_ * 20);

    // Reset full document and default format to crisp base styling
    CHARFORMAT2W baseCf{};
    baseCf.cbSize      = sizeof(CHARFORMAT2W);
    baseCf.dwMask      = CFM_FACE | CFM_SIZE | CFM_COLOR | CFM_BACKCOLOR |
                         CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT;
    baseCf.dwEffects   = 0;
    baseCf.yHeight     = baseHeight;
    baseCf.crTextColor = textColor_;
    baseCf.crBackColor = bgColor_;
    lstrcpynW(baseCf.szFaceName, fontMonospace_ ? L"Consolas" : L"Segoe UI", LF_FACESIZE);

    SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&baseCf));
    SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_ALL, reinterpret_cast<LPARAM>(&baseCf));

    const MarkdownColors mc = GetMarkdownColors(theme_);
    const LONG           h1 = (baseHeight * 155) / 100;
    const LONG           h2 = (baseHeight * 130) / 100;
    const LONG           h3 = (baseHeight * 115) / 100;

    for (const auto& sp : spans) {
        CHARRANGE cr{};
        cr.cpMin = static_cast<LONG>(sp.start);
        cr.cpMax = static_cast<LONG>(sp.start + sp.length);
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&cr));

        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(CHARFORMAT2W);
        switch (sp.kind) {
            case notes::MarkdownSpanKind::Heading1:
                cf.dwMask      = CFM_SIZE | CFM_BOLD | CFM_COLOR;
                cf.dwEffects   = CFE_BOLD;
                cf.yHeight     = h1;
                cf.crTextColor = mc.heading1;
                break;
            case notes::MarkdownSpanKind::Heading2:
                cf.dwMask      = CFM_SIZE | CFM_BOLD | CFM_COLOR;
                cf.dwEffects   = CFE_BOLD;
                cf.yHeight     = h2;
                cf.crTextColor = mc.heading2;
                break;
            case notes::MarkdownSpanKind::Heading3:
                cf.dwMask      = CFM_SIZE | CFM_BOLD | CFM_COLOR;
                cf.dwEffects   = CFE_BOLD;
                cf.yHeight     = h3;
                cf.crTextColor = mc.heading3;
                break;
            case notes::MarkdownSpanKind::Bold:
                cf.dwMask    = CFM_BOLD;
                cf.dwEffects = CFE_BOLD;
                break;
            case notes::MarkdownSpanKind::Italic:
                cf.dwMask    = CFM_ITALIC;
                cf.dwEffects = CFE_ITALIC;
                break;
            case notes::MarkdownSpanKind::BoldItalic:
                cf.dwMask    = CFM_BOLD | CFM_ITALIC;
                cf.dwEffects = CFE_BOLD | CFE_ITALIC;
                break;
            case notes::MarkdownSpanKind::Strikethrough:
                cf.dwMask      = CFM_STRIKEOUT | CFM_COLOR;
                cf.dwEffects   = CFE_STRIKEOUT;
                cf.crTextColor = mc.mutedDone;
                break;
            case notes::MarkdownSpanKind::InlineCode:
            case notes::MarkdownSpanKind::CodeBlock:
                cf.dwMask      = CFM_FACE | CFM_COLOR | CFM_BACKCOLOR;
                cf.dwEffects   = 0;
                cf.crTextColor = mc.codeFg;
                cf.crBackColor = mc.codeBg;
                lstrcpynW(cf.szFaceName, L"Consolas", LF_FACESIZE);
                break;
            case notes::MarkdownSpanKind::LinkLabel:
                cf.dwMask      = CFM_COLOR | CFM_UNDERLINE;
                cf.dwEffects   = CFE_UNDERLINE;
                cf.crTextColor = mc.linkColor;
                break;
            case notes::MarkdownSpanKind::LinkUrl:
                cf.dwMask      = CFM_COLOR;
                cf.crTextColor = mc.syntaxMuted;
                break;
            case notes::MarkdownSpanKind::Blockquote:
                cf.dwMask      = CFM_ITALIC | CFM_COLOR;
                cf.dwEffects   = CFE_ITALIC;
                cf.crTextColor = mc.quoteColor;
                break;
            case notes::MarkdownSpanKind::ListMarker:
            case notes::MarkdownSpanKind::TaskUnchecked:
                cf.dwMask      = CFM_BOLD | CFM_COLOR;
                cf.dwEffects   = CFE_BOLD;
                cf.crTextColor = mc.listMarker;
                break;
            case notes::MarkdownSpanKind::TaskChecked:
                cf.dwMask      = CFM_BOLD | CFM_COLOR;
                cf.dwEffects   = CFE_BOLD;
                cf.crTextColor = mc.taskChecked;
                break;
            case notes::MarkdownSpanKind::TaskDoneText:
                cf.dwMask      = CFM_STRIKEOUT | CFM_COLOR;
                cf.dwEffects   = CFE_STRIKEOUT;
                cf.crTextColor = mc.mutedDone;
                break;
            case notes::MarkdownSpanKind::HorizontalRule:
                cf.dwMask      = CFM_COLOR;
                cf.crTextColor = mc.syntaxMuted;
                break;
            case notes::MarkdownSpanKind::SyntaxMarker:
            default:
                cf.dwMask      = CFM_COLOR;
                cf.crTextColor = mc.syntaxMuted;
                break;
        }
        SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&cf));
    }

    // Restore selection & scroll position
    SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&savedSel));
    if (savedSel.cpMin == savedSel.cpMax) {
        // Prevent newly typed chars immediately after a syntax token from inheriting dimmed styling
        const size_t pos         = static_cast<size_t>(std::max<LONG>(0, savedSel.cpMin));
        bool         insideStyle = false;
        for (const auto& sp : spans) {
            if (sp.kind != notes::MarkdownSpanKind::SyntaxMarker && pos > sp.start &&
                pos < sp.start + sp.length) {
                insideStyle = true;
                break;
            }
        }
        if (!insideStyle) {
            SendMessageW(hwnd_, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&baseCf));
        }
    }
    SendMessageW(hwnd_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&savedScroll));

    if (doc != nullptr) {
        doc->Undo(tomResume, nullptr);
        doc->Unfreeze(&freezeCount);
    } else {
        SendMessageW(hwnd_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    SendMessageW(hwnd_, EM_SETEVENTMASK, 0, prevMask);
}

void NotesEditorControl::ApplyInlineShortcut(const std::wstring& marker) {
    if (!IsCreated()) {
        return;
    }

    const std::wstring text = GetText();
    CHARRANGE          sel{};
    if (usingRichEdit_) {
        SendMessageW(hwnd_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
    } else {
        DWORD a = 0;
        DWORD b = 0;
        SendMessageW(hwnd_, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
        sel.cpMin = static_cast<LONG>(a);
        sel.cpMax = static_cast<LONG>(b);
    }

    const size_t s = static_cast<size_t>(std::max<LONG>(0, std::min(sel.cpMin, sel.cpMax)));
    const size_t e = static_cast<size_t>(std::max<LONG>(0, std::max(sel.cpMin, sel.cpMax)));
    const size_t mLen = marker.size();

    size_t             replaceStart = s;
    size_t             replaceEnd   = e;
    std::wstring       replacement;
    size_t             newStart = s;
    size_t             newEnd   = e;

    if (s >= mLen && e + mLen <= text.size() &&
        text.compare(s - mLen, mLen, marker) == 0 &&
        text.compare(e, mLen, marker) == 0) {
        replaceStart = s - mLen;
        replaceEnd   = e + mLen;
        replacement  = text.substr(s, e - s);
        newStart     = s - mLen;
        newEnd       = e - mLen;
    } else if (e - s >= 2 * mLen &&
               text.compare(s, mLen, marker) == 0 &&
               text.compare(e - mLen, mLen, marker) == 0) {
        replacement = text.substr(s + mLen, (e - s) - 2 * mLen);
        newStart    = s;
        newEnd      = e - 2 * mLen;
    } else {
        replacement = marker + text.substr(s, e - s) + marker;
        newStart    = s + mLen;
        newEnd      = e + mLen;
    }

    const std::wstring crlfRepl = notes::NotesStore::NormalizeLineEndingsToCrLf(replacement);
    if (usingRichEdit_) {
        CHARRANGE target{static_cast<LONG>(replaceStart), static_cast<LONG>(replaceEnd)};
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&target));
        SendMessageW(hwnd_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(crlfRepl.c_str()));
        CHARRANGE finalSel{static_cast<LONG>(newStart), static_cast<LONG>(newEnd)};
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&finalSel));
        ApplyMarkdownFormatting();
    } else {
        SendMessageW(hwnd_, EM_SETSEL, replaceStart, replaceEnd);
        SendMessageW(hwnd_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(crlfRepl.c_str()));
        SendMessageW(hwnd_, EM_SETSEL, newStart, newEnd);
    }
}

void NotesEditorControl::ApplyHeadingShortcut(int level) {
    if (!IsCreated()) {
        return;
    }

    const std::wstring text = GetText();
    CHARRANGE          sel{};
    if (usingRichEdit_) {
        SendMessageW(hwnd_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&sel));
    } else {
        DWORD a = 0;
        DWORD b = 0;
        SendMessageW(hwnd_, EM_GETSEL, reinterpret_cast<WPARAM>(&a), reinterpret_cast<LPARAM>(&b));
        sel.cpMin = static_cast<LONG>(a);
        sel.cpMax = static_cast<LONG>(b);
    }

    const size_t caret     = static_cast<size_t>(std::max<LONG>(0, sel.cpMax));
    const size_t prevNl    = (caret > 0 && caret <= text.size()) ? text.rfind(L'\n', caret - 1)
                                                                 : std::wstring::npos;
    const size_t lineStart = (prevNl == std::wstring::npos) ? 0 : (prevNl + 1);
    const size_t nextNl    = text.find(L'\n', lineStart);
    const size_t lineEnd   = (nextNl == std::wstring::npos) ? text.size() : nextNl;

    size_t             newCaret  = caret;
    const std::wstring updated   = notes::MarkdownParser::ToggleHeadingLevel(text, caret, level, newCaret);
    const size_t       newNextNl = updated.find(L'\n', lineStart);
    const size_t       newLineEnd = (newNextNl == std::wstring::npos) ? updated.size() : newNextNl;
    const std::wstring newLine   = updated.substr(lineStart, newLineEnd - lineStart);

    if (usingRichEdit_) {
        CHARRANGE target{static_cast<LONG>(lineStart), static_cast<LONG>(lineEnd)};
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&target));
        SendMessageW(hwnd_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(newLine.c_str()));
        CHARRANGE finalSel{static_cast<LONG>(newCaret), static_cast<LONG>(newCaret)};
        SendMessageW(hwnd_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&finalSel));
        ApplyMarkdownFormatting();
    } else {
        SendMessageW(hwnd_, EM_SETSEL, lineStart, lineEnd);
        SendMessageW(hwnd_, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(newLine.c_str()));
        SendMessageW(hwnd_, EM_SETSEL, newCaret, newCaret);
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
    if (msg == WM_TIMER && wParam == kTimerMarkdownDebounce) {
        CancelMarkdownTimer();
        ApplyMarkdownFormatting();
        return 0;
    }

    if (msg == WM_PASTE && usingRichEdit_ && markdownEnabled_) {
        // Always paste plain Unicode text in Markdown mode so foreign RTF/HTML cannot leak in
        if (IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE ||
            IsClipboardFormatAvailable(CF_TEXT) != FALSE) {
            SendMessageW(hwnd, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
            RefreshMarkdownFormatting(false);
        }
        return 0;
    }

    const bool ctrlDown  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool altDown   = (GetKeyState(VK_MENU) & 0x8000) != 0;

    if (msg == WM_KEYDOWN) {
        if (ctrlDown && !altDown) {
            if (!shiftDown && wParam == 'S') {
                if (onShortcut_) onShortcut_(EditorShortcut::Save);
                return 0;
            }
            if (!shiftDown && wParam == 'N') {
                if (onShortcut_) onShortcut_(EditorShortcut::NewPage);
                return 0;
            }
            if (!shiftDown && wParam == 'F') {
                if (onShortcut_) onShortcut_(EditorShortcut::FocusSearch);
                return 0;
            }
            if (markdownEnabled_) {
                if (!shiftDown && wParam == 'B') {
                    ApplyInlineShortcut(L"**");
                    return 0;
                }
                if (!shiftDown && wParam == 'I') {
                    ApplyInlineShortcut(L"*");
                    return 0;
                }
                if (!shiftDown && wParam == 'E') {
                    ApplyInlineShortcut(L"`");
                    return 0;
                }
                if (shiftDown && wParam == 'X') {
                    ApplyInlineShortcut(L"~~");
                    return 0;
                }
                if (!shiftDown && (wParam == '1' || wParam == '2' || wParam == '3')) {
                    ApplyHeadingShortcut(static_cast<int>(wParam - '0'));
                    return 0;
                }
            }
            if (!shiftDown && wParam == 'A' && !usingRichEdit_) {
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
        if (wParam == 0x13 || wParam == 0x0E || wParam == 0x06 || wParam == VK_TAB) {
            return 0;
        }
        if (markdownEnabled_ && (wParam == 0x02 || wParam == 0x09 || wParam == 0x05)) {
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
