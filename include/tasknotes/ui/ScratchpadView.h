#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"
#include "tasknotes/model/Types.h"
#include "tasknotes/notes/NoteTypes.h"
#include "tasknotes/ui/NotesEditorControl.h"

#include <cstdint>
#include <functional>
#include <string>

namespace tasknotes::ui {

enum class ScratchpadAction {
    None = 0,
    Clear
};

struct ScratchpadPalette {
    COLORREF background    = RGB(32, 32, 34);
    COLORREF cardBg        = RGB(43, 43, 46);
    COLORREF cardBorder    = RGB(60, 60, 66);
    COLORREF inputBg       = RGB(38, 38, 42);
    COLORREF textPrimary   = RGB(246, 246, 248);
    COLORREF textSecondary = RGB(168, 170, 176);
    COLORREF accent        = RGB(96, 205, 255);
    COLORREF buttonBg      = RGB(52, 52, 56);
    COLORREF buttonHover   = RGB(68, 68, 74);
    COLORREF dangerHover   = RGB(180, 48, 48);
};

struct ScratchpadLayout {
    RECT paneRect       = {0, 0, 0, 0};
    RECT headerRect     = {0, 0, 0, 0};
    RECT clearBtn       = {0, 0, 0, 0};
    RECT editorBoxRect  = {0, 0, 0, 0};
    RECT editorCtrlRect = {0, 0, 0, 0};
    RECT statusBarRect  = {0, 0, 0, 0};
};

struct ScratchpadViewModel {
    bool                 wordWrap    = true;
    bool                 monospace   = false;
    uint8_t              fontSizePt  = constants::kDefaultNotesFontPt;
    model::SystemTheme   systemTheme = model::SystemTheme::Dark;
    int                  dpiScale    = constants::kBaseDpi;
    bool                 hasContent  = false;
    notes::NoteTextStats stats{};
    ScratchpadAction     hovered     = ScratchpadAction::None;
};

// Pageless, session-only temporary writing view hosted in DashboardWindow.
// Content stays strictly in RAM (never written to disk or Registry) and is
// discarded automatically when TaskNotes exits or when the user clicks Clear.
class ScratchpadView {
public:
    static constexpr UINT kCtrlIdBody = 4004;

    using ChangeCallback = std::function<void(const std::wstring&)>;

    ScratchpadView() = default;
    ~ScratchpadView();

    ScratchpadView(const ScratchpadView&) = delete;
    ScratchpadView& operator=(const ScratchpadView&) = delete;

    bool Initialize(HWND                                 hostHwnd,
                    HINSTANCE                            instance,
                    NotesEditorControl::ShortcutCallback onShortcut = {},
                    ChangeCallback                       onChanged  = {});
    void Shutdown() noexcept;

    // Syncs visual settings, theme, bounds, and child control visibility.
    void UpdateView(const ScratchpadViewModel& viewModel,
                    const RECT&                editorBounds,
                    bool                       showEditor);

    void         SetText(const std::wstring& lfText);
    std::wstring GetText() const;
    void         ClearContent();
    bool         HasContent() const noexcept;
    void         FocusBody() const;

    const notes::NoteTextStats& LiveStats() const noexcept;
    ScratchpadAction            Hovered() const noexcept;

    // Host window message forwarding hooks.
    bool HandleCommand(WPARAM wParam, LPARAM lParam);
    bool HandleNotify(LPARAM lParam);
    bool HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush);
    bool HandleMouseMove(int x, int y);
    void HandleMouseLeave();
    bool HandleLButtonUp(int x, int y);

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                        targetDc,
                   const RECT&                editorBounds,
                   bool                       showEditor,
                   const ScratchpadViewModel& viewModel);

    // Pure static helpers (100% unit-testable without live windows):
    static ScratchpadPalette GetPaletteForTheme(model::SystemTheme theme) noexcept;
    static ScratchpadLayout  ComputeLayout(const RECT& editorBounds, int dpi) noexcept;
    static ScratchpadAction  HitTest(int                     x,
                                     int                     y,
                                     const ScratchpadLayout& layout,
                                     bool                    showEditor) noexcept;

private:
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void RecalculateLayout();
    void SyncChildControls();
    void RefreshLiveStats();

    HWND                                 hostHwnd_ = nullptr;
    HINSTANCE                            instance_ = nullptr;
    NotesEditorControl::ShortcutCallback onShortcut_{};
    ChangeCallback                       onChanged_{};
    NotesEditorControl                   editorCtrl_{};

    ScratchpadViewModel viewModel_{};
    RECT                editorBounds_ = {0, 0, 0, 0};
    ScratchpadLayout    layout_{};
    bool                showEditor_   = false;
    bool                hasContent_   = false;

    int   fontDpi_   = 0;
    HFONT titleFont_ = nullptr;
    HFONT labelFont_ = nullptr;
    HFONT tinyFont_  = nullptr;
};

} // namespace tasknotes::ui
