#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"
#include "tasknotes/model/Types.h"
#include "tasknotes/notes/NoteTypes.h"
#include "tasknotes/ui/NotesEditorControl.h"
#include "tasknotes/ui/ScrollHelper.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tasknotes::ui {

enum class NotesAction {
    None = 0,
    NewPage,
    SelectPage,
    TogglePinPage,
    DeletePage,
    UndoDelete,
    SavePage,
    ClearSearch
};

struct NotesHitResult {
    NotesAction action = NotesAction::None;
    uint64_t    pageId = 0;
};

struct NotesPalette {
    COLORREF background    = RGB(32, 32, 34);
    COLORREF paneBg        = RGB(24, 24, 26); // Matches DashboardWindow unified sidebar
    COLORREF cardBg        = RGB(43, 43, 46);
    COLORREF cardBorder    = RGB(60, 60, 66);
    COLORREF inputBg       = RGB(38, 38, 42);
    COLORREF textPrimary   = RGB(246, 246, 248);
    COLORREF textSecondary = RGB(168, 170, 176);
    COLORREF accent        = RGB(96, 205, 255);
    COLORREF buttonBg      = RGB(52, 52, 56);
    COLORREF buttonHover   = RGB(68, 68, 74);
    COLORREF buttonActive  = RGB(0, 103, 192);
    COLORREF activeText    = RGB(255, 255, 255);
    COLORREF dangerHover   = RGB(180, 48, 48);
    COLORREF pinColor      = RGB(245, 196, 66);
    COLORREF unsavedColor  = RGB(245, 185, 66);
};

struct NotesPageRowRects {
    uint64_t pageId      = 0;
    RECT     rowRect     = {0, 0, 0, 0};
    RECT     titleRect   = {0, 0, 0, 0};
    RECT     previewRect = {0, 0, 0, 0};
    RECT     deleteBtn   = {0, 0, 0, 0};
};

struct NotesLayout {
    bool pagesVisible = true;

    // Unified Application Sidebar — Pages navigation section
    RECT pagesPaneRect    = {0, 0, 0, 0};
    RECT searchBoxRect    = {0, 0, 0, 0};
    RECT searchEditRect   = {0, 0, 0, 0};
    RECT clearSearchBtn   = {0, 0, 0, 0};
    RECT pagesListRect    = {0, 0, 0, 0};
    RECT undoDeleteBanner = {0, 0, 0, 0};

    // Right Text Page editor pane (minimalist: Title input + Star button only)
    RECT editorPaneRect = {0, 0, 0, 0};
    RECT titleBoxRect   = {0, 0, 0, 0};
    RECT titleEditRect  = {0, 0, 0, 0};
    RECT pinBtn         = {0, 0, 0, 0};
    RECT editorBoxRect  = {0, 0, 0, 0};
    RECT editorCtrlRect = {0, 0, 0, 0};
    RECT statusBarRect  = {0, 0, 0, 0};
};

struct NotesViewModel {
    const std::vector<notes::NotePageMeta>* pages                  = nullptr;
    uint64_t                                activePageId           = 0;
    bool                                    activePagePinned       = false;
    int64_t                                 activeUpdatedUtc       = 0;
    bool                                    dirty                  = false;
    bool                                    canUndoDelete          = false;
    bool                                    wordWrap               = true;
    bool                                    autoSave               = true;
    bool                                    monospace              = false;
    bool                                    markdownEnabled        = true;
    uint8_t                                 fontSizePt             = constants::kDefaultNotesFontPt;
    model::SystemTheme                      systemTheme            = model::SystemTheme::Dark;
    int                                     dpiScale               = constants::kBaseDpi;
    int                                     pagesScroll            = 0;
    bool                                    pagesScrollbarHovered  = false;
    bool                                    pagesScrollbarDragging = false;
    std::wstring                            searchQuery;
    notes::NoteTextStats                    stats{};
    NotesHitResult                          hovered{};
};

// Reusable multi-page Notepad workspace view spanning two Dashboard regions:
//   1. The unified Application Sidebar's Pages list & search section (sidebarBounds).
//   2. The distraction-free right Text Page editor with Title + Star button only (editorBounds).
class NotesWorkspaceView {
public:
    static constexpr UINT     kCtrlIdSearch     = 4001;
    static constexpr UINT     kCtrlIdTitle      = 4002;
    static constexpr UINT     kCtrlIdBody       = 4003;
    static constexpr UINT_PTR kTimerAutoSave    = 101;
    static constexpr UINT_PTR kTimerPagesScroll = 102;

    using ActionCallback = std::function<void(NotesAction, uint64_t)>;
    using SaveCallback   = std::function<void(uint64_t pageId,
                                              const std::wstring& title,
                                              const std::wstring& body)>;
    using SearchCallback = std::function<void(const std::wstring& query)>;

    NotesWorkspaceView() = default;
    ~NotesWorkspaceView();

    NotesWorkspaceView(const NotesWorkspaceView&) = delete;
    NotesWorkspaceView& operator=(const NotesWorkspaceView&) = delete;

    bool Initialize(HWND           hostHwnd,
                    HINSTANCE      instance,
                    ActionCallback onAction,
                    SaveCallback   onSavePage,
                    SearchCallback onSearchChanged);
    void Shutdown() noexcept;

    // Loads a page into the title and body controls (without triggering dirty state).
    void LoadPageContent(const notes::NotePage& page, bool focusTitle = false);
    void ClearEditorContent();

    // Syncs view model, child control visibility, fonts, theme, and bounds across both regions.
    void UpdateView(const NotesViewModel& viewModel,
                    const RECT&           sidebarBounds,
                    const RECT&           editorBounds,
                    bool                  showSidebarPages,
                    bool                  showEditor);

    // Flushes any unsaved edits immediately via onSavePage_.
    bool FlushIfDirty();

    bool                        IsDirty() const noexcept;
    bool                        HasExplicitTitle() const noexcept;
    std::wstring                CurrentTitleText() const;
    uint64_t                    LoadedPageId() const noexcept;
    int                         PagesScroll() const noexcept;
    bool                        PagesScrollbarHovered() const noexcept;
    bool                        PagesScrollbarDragging() const noexcept;
    const notes::NoteTextStats& LiveStats() const noexcept;
    const NotesHitResult&       Hovered() const noexcept;

    // Host window message forwarding hooks.
    bool HandleCommand(WPARAM wParam, LPARAM lParam);
    bool HandleNotify(LPARAM lParam);
    bool HandleTimer(WPARAM timerId);
    bool HandleCtlColorEdit(HDC dc, HWND editHwnd, HBRUSH& outBrush);
    bool HandleLButtonDown(int x, int y);
    bool HandleMouseMove(int x, int y, WPARAM wParam = 0);
    void HandleMouseLeave();
    bool HandleMouseWheel(int x, int y, int rawWheelDelta);
    bool HandleLButtonUp(int x, int y);
    void HandleCaptureLost();

    void FocusSearch();
    void FocusBody();
    void ClearSearchInput();

    // Headless-testable rendering entry point painting directly onto targetDc.
    bool PaintToDc(HDC                   targetDc,
                   const RECT&           sidebarBounds,
                   const RECT&           editorBounds,
                   bool                  showSidebarPages,
                   bool                  showEditor,
                   const NotesViewModel& viewModel);

    // Pure static helpers (100% unit-testable without live windows):
    static NotesPalette                   GetPaletteForTheme(model::SystemTheme theme) noexcept;
    static NotesLayout                    ComputeLayout(const RECT& sidebarBounds,
                                                        const RECT& editorBounds,
                                                        int         dpi,
                                                        bool        hasActivePage,
                                                        bool        canUndoDelete,
                                                        bool        hasSearchQuery) noexcept;
    static std::vector<NotesPageRowRects> ComputePageRows(const RECT&                             listRect,
                                                          const std::vector<notes::NotePageMeta>& pages,
                                                          int                                     scrollOffset,
                                                          int                                     dpi);
    static NotesHitResult                 HitTest(int                                   x,
                                                  int                                   y,
                                                  const NotesLayout&                    layout,
                                                  const std::vector<NotesPageRowRects>& pageRows,
                                                  bool                                  showSidebarPages,
                                                  bool                                  showEditor,
                                                  bool                                  hasActivePage,
                                                  bool                                  canUndoDelete,
                                                  bool                                  hasSearchQuery) noexcept;

private:
    bool EnsureFonts(int dpi);
    void DestroyFonts() noexcept;
    void EnsureInputBrush(COLORREF color);
    void DestroyInputBrush() noexcept;
    void SyncChildControls();
    void RecalculateLayout();
    void MarkDirtyAndScheduleAutoSave();
    void CancelAutoSaveTimer() noexcept;
    void StartPagesScrollTimer();
    void StopPagesScrollTimer() noexcept;
    void EndPagesScrollbarDrag() noexcept;
    int  ComputePagesTotalHeight(int dpi) const noexcept;
    void RefreshLiveStats();
    void SyncAutoTitleFromBody();
    void OnShortcut(EditorShortcut shortcut);

    std::wstring ReadTitleText() const;
    std::wstring ReadSearchText() const;

    static LRESULT CALLBACK TitleSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK SearchSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND           hostHwnd_ = nullptr;
    HINSTANCE      instance_ = nullptr;
    ActionCallback onAction_{};
    SaveCallback   onSavePage_{};
    SearchCallback onSearchChanged_{};

    HWND               searchEditHwnd_ = nullptr;
    HWND               titleEditHwnd_  = nullptr;
    WNDPROC            origSearchProc_ = nullptr;
    WNDPROC            origTitleProc_  = nullptr;
    NotesEditorControl editorCtrl_{};

    NotesViewModel                 viewModel_{};
    RECT                           sidebarBounds_          = {0, 0, 0, 0};
    RECT                           editorBounds_           = {0, 0, 0, 0};
    NotesLayout                    layout_{};
    std::vector<NotesPageRowRects> pageRows_{};
    ScrollState                    pagesScroll_{};
    ScrollbarMetrics               pagesScrollbar_{};
    bool                           pagesScrollTimerActive_ = false;
    bool                           showSidebarPages_       = false;
    bool                           showEditor_             = false;
    uint64_t                       loadedPageId_           = 0;
    bool                           dirty_                  = false;
    bool                           hasExplicitTitle_       = false;
    bool                           autoSaveTimerActive_    = false;
    int                            suppressTextEvents_     = 0;

    int      fontDpi_         = 0;
    HFONT    titleFont_       = nullptr;
    HFONT    labelFont_       = nullptr;
    HFONT    smallFont_       = nullptr;
    HFONT    tinyFont_        = nullptr;
    HBRUSH   inputBrush_      = nullptr;
    COLORREF inputBrushColor_ = CLR_INVALID;

    // Cached placement state to avoid redundant SetWindowPos/WM_SETFONT flicker
    bool  searchVisible_  = false;
    bool  titleVisible_   = false;
    RECT  lastSearchRect_ = {0, 0, 0, 0};
    RECT  lastTitleRect_  = {0, 0, 0, 0};
    HFONT lastSearchFont_ = nullptr;
    HFONT lastTitleFont_  = nullptr;
};

} // namespace tasknotes::ui
