#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/ScratchpadView.h"

#include <cstdint>
#include <iostream>

namespace {

int gScratchpadFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gScratchpadFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct DibSurface {
    HDC       dc     = nullptr;
    HBITMAP   bmp    = nullptr;
    HGDIOBJ   oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    int       width  = 0;
    int       height = 0;

    DibSurface(int w, int h) : width(w), height(h) {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits                  = nullptr;
        bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp != nullptr) {
            pixels = static_cast<uint32_t*>(bits);
            oldBmp = SelectObject(dc, bmp);
        }
    }

    ~DibSurface() {
        if (dc != nullptr) {
            if (oldBmp != nullptr) SelectObject(dc, oldBmp);
            if (bmp != nullptr) DeleteObject(bmp);
            DeleteDC(dc);
        }
    }
};

} // namespace

int RunScratchpadViewTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::model;
    gScratchpadFailures = 0;

    // 1. Layout invariants at 96 DPI and 144 DPI
    const RECT editorBounds{226, 14, 766, 526};
    const auto layout = ScratchpadView::ComputeLayout(editorBounds, 96);
    ExpectTrue(layout.headerRect.left == editorBounds.left &&
                   layout.headerRect.right < layout.clearBtn.left &&
                   layout.clearBtn.right == editorBounds.right,
               "Scratchpad_HeaderAndClearBtnNonOverlapping");
    ExpectTrue(layout.editorBoxRect.top > layout.headerRect.bottom &&
                   layout.editorBoxRect.bottom < layout.statusBarRect.top,
               "Scratchpad_EditorBetweenHeaderAndStatusBar");
    ExpectTrue(layout.editorCtrlRect.left > layout.editorBoxRect.left &&
                   layout.editorCtrlRect.right < layout.editorBoxRect.right &&
                   layout.editorCtrlRect.top > layout.editorBoxRect.top &&
                   layout.editorCtrlRect.bottom < layout.editorBoxRect.bottom,
               "Scratchpad_EditorControlInsetInsideFrame");

    const auto layoutHiDpi = ScratchpadView::ComputeLayout(RECT{340, 21, 1149, 789}, 144);
    ExpectTrue((layoutHiDpi.clearBtn.right - layoutHiDpi.clearBtn.left) >
                   (layout.clearBtn.right - layout.clearBtn.left),
               "Scratchpad_ScalesWithHiDpi");

    // 2. Hit-testing for Clear button when visible vs hidden
    const int clearCx = (layout.clearBtn.left + layout.clearBtn.right) / 2;
    const int clearCy = (layout.clearBtn.top + layout.clearBtn.bottom) / 2;
    ExpectTrue(ScratchpadView::HitTest(clearCx, clearCy, layout, true) == ScratchpadAction::Clear,
               "Scratchpad_HitTestClearWhenVisible");
    ExpectTrue(ScratchpadView::HitTest(clearCx, clearCy, layout, false) == ScratchpadAction::None,
               "Scratchpad_HitTestIgnoredWhenHidden");
    ExpectTrue(ScratchpadView::HitTest(layout.headerRect.left + 4, clearCy, layout, true) ==
                   ScratchpadAction::None,
               "Scratchpad_HitTestOutsideClearReturnsNone");

    // 3. Headless PaintToDc verification (Dark & Light)
    ScratchpadView      view;
    ScratchpadViewModel vm{};
    vm.systemTheme = SystemTheme::Dark;
    vm.dpiScale    = 96;
    vm.hasContent  = true;
    vm.hovered     = ScratchpadAction::Clear;
    vm.stats       = {2, 8, 12, 64};

    DibSurface darkSurf(780, 540);
    ExpectTrue(view.PaintToDc(darkSurf.dc, editorBounds, true, vm),
               "Scratchpad_PaintDarkSucceeds");
    ExpectTrue(!view.PaintToDc(darkSurf.dc, editorBounds, false, vm),
               "Scratchpad_PaintSkippedWhenHidden");

    vm.systemTheme = SystemTheme::Light;
    vm.dpiScale    = 144;
    vm.hasContent  = false;
    vm.hovered     = ScratchpadAction::None;
    DibSurface lightSurf(1170, 810);
    ExpectTrue(view.PaintToDc(lightSurf.dc, RECT{340, 21, 1149, 789}, true, vm),
               "Scratchpad_PaintLightHiDpiSucceeds");

    // 4. Live Win32 hidden-host smoke test (in-memory only, clear resets content & stats)
    HWND hiddenHost = CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ExpectTrue(hiddenHost != nullptr, "Scratchpad_CreateHiddenHost");
    if (hiddenHost != nullptr) {
        ScratchpadView liveView;
        int            changeCallbackCount = 0;
        std::wstring   lastCallbackText;
        ExpectTrue(liveView.Initialize(
                       hiddenHost,
                       GetModuleHandleW(nullptr),
                       {},
                       [&](const std::wstring& txt) {
                           ++changeCallbackCount;
                           lastCallbackText = txt;
                       }),
                   "Scratchpad_InitializeSucceeds");
        ScratchpadViewModel liveVm{};
        liveVm.systemTheme = SystemTheme::Dark;
        liveVm.dpiScale    = 96;
        liveVm.wordWrap    = true;
        liveVm.monospace   = false;
        liveVm.fontSizePt  = 10;
        liveView.UpdateView(liveVm, RECT{10, 10, 390, 290}, true);

        ExpectTrue(!liveView.HasContent() && liveView.GetText().empty(),
                   "Scratchpad_StartsEmpty");

        liveView.SetText(L"Temporary draft line 1\nSecond line");
        ExpectTrue(changeCallbackCount == 0,
                   "Scratchpad_ProgrammaticSetTextDoesNotTriggerChangeCallback");
        ExpectTrue(liveView.HasContent() &&
                       liveView.GetText() == L"Temporary draft line 1\nSecond line",
                   "Scratchpad_InMemoryTextRoundTrip");
        ExpectTrue(liveView.LiveStats().wordCount == 6 && liveView.LiveStats().charCount > 0,
                   "Scratchpad_UpdatesLiveStats");

        // Hide and re-show preserves session text in memory
        liveView.UpdateView(liveVm, RECT{10, 10, 390, 290}, false);
        liveView.UpdateView(liveVm, RECT{10, 10, 390, 290}, true);
        ExpectTrue(liveView.GetText() == L"Temporary draft line 1\nSecond line",
                   "Scratchpad_PreservesTextAcrossHideShow");

        // Clear resets text & stats completely and notifies sync callback
        liveView.ClearContent();
        ExpectTrue(!liveView.HasContent() && liveView.GetText().empty() &&
                       liveView.LiveStats().wordCount == 0 && liveView.LiveStats().charCount == 0,
                   "Scratchpad_ClearContentWipesTextAndStats");
        ExpectTrue(changeCallbackCount == 1 && lastCallbackText.empty(),
                   "Scratchpad_ClearNotifiesSyncCallback");

        liveView.Shutdown();
        DestroyWindow(hiddenHost);
    }

    return gScratchpadFailures;
}
