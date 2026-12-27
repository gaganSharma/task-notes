#pragma once

#include "tasknotes/core/Constants.h"
#include "tasknotes/core/Platform.h"

#include <cstdint>

namespace tasknotes::ui {

enum class ScrollbarHit {
    None = 0,
    Thumb,
    TrackAbove,
    TrackBelow
};

struct ScrollbarMetrics {
    bool visible       = false;
    int  viewportH     = 0;
    int  contentH      = 0;
    int  maxScroll     = 0;
    RECT trackHitRect  = {0, 0, 0, 0}; // Generous hit zone for grabbing/hovering
    RECT trackDrawRect = {0, 0, 0, 0}; // Visual rail shown when expanded
    RECT thumbDrawRect = {0, 0, 0, 0}; // Visual thumb pill (4px idle -> 8px expanded)
};

struct ScrollState {
    int  offset          = 0;     // Current rendered scroll offset in pixels
    int  targetOffset    = 0;     // Easing target offset for stepped mouse wheels
    int  wheelRemainder  = 0;     // Sub-notch fractional accumulator (1/120th pixel units)
    bool dragging        = false; // Active mouse-captured scrollbar thumb drag
    int  dragGrabOffsetY = 0;     // Pointer Y offset relative to thumb top at drag start
    bool hovered         = false; // Pointer currently inside trackHitRect
};

struct ScrollWheelResult {
    bool changed       = false;
    bool needAnimation = false;
};

// Zero-dependency reusable scroll engine & Windows 11 Fluent expanding scrollbar helper.
// Handles sub-notch Precision Touchpad deltas without truncation, 60 FPS ease-out for
// discrete mouse wheels, direct thumb dragging, track click-to-jump, and touch/VSCROLL deltas.
class ScrollHelper {
public:
    static constexpr UINT kSmoothScrollIntervalMs = 16; // ~60 FPS ease-out

    // Pure geometry & hit-testing (unit-testable without live windows):
    static int              TrackHitWidthPx(int dpi) noexcept;
    static ScrollbarMetrics ComputeMetrics(const RECT& viewport,
                                           int         contentHeight,
                                           int         scrollOffset,
                                           int         dpi,
                                           bool        expanded) noexcept;
    static ScrollbarHit     HitTest(int x, int y, const ScrollbarMetrics& metrics) noexcept;
    static int              OffsetFromThumbTop(int                     desiredThumbTop,
                                               const ScrollbarMetrics& metrics) noexcept;

    // Clamps offset & targetOffset cleanly to [0, maxScroll].
    static void ClampState(ScrollState& state, int viewportH, int contentH) noexcept;

    // Applies raw WM_MOUSEWHEEL delta (GET_WHEEL_DELTA_WPARAM).
    // Pass scrollLines = 0 to query SPI_GETWHEELSCROLLLINES automatically, or >0 / -1 (page) in tests.
    static ScrollWheelResult ApplyWheelDelta(ScrollState& state,
                                             int          rawWheelDelta,
                                             int          viewportH,
                                             int          contentH,
                                             int          dpi,
                                             int          scrollLines = 0) noexcept;

    // Applies a direct vertical pixel delta (+ scrolls down, - scrolls up).
    static bool ScrollByPixels(ScrollState& state,
                               int          deltaPx,
                               int          viewportH,
                               int          contentH) noexcept;

    // Advances smooth ease-out animation by one 16ms tick. Returns true while still animating.
    static bool StepAnimation(ScrollState& state,
                              int          viewportH,
                              int          contentH,
                              bool*        outChanged = nullptr) noexcept;

    // Direct thumb drag & track click-to-jump interactions.
    static bool BeginDrag(ScrollState&            state,
                          int                     mouseX,
                          int                     mouseY,
                          const ScrollbarMetrics& metrics) noexcept;
    static bool UpdateDrag(ScrollState&            state,
                           int                     mouseY,
                           const ScrollbarMetrics& metrics) noexcept;
    static void EndDrag(ScrollState& state) noexcept;

    // Queries Windows SPI_GETWHEELSCROLLLINES (-1 represents WHEEL_PAGESCROLL).
    static int QuerySystemWheelScrollLines() noexcept;

    // Renders a Windows 11 Fluent rounded expanding scrollbar onto targetDc.
    static void PaintScrollbar(HDC                     dc,
                               const ScrollbarMetrics& metrics,
                               COLORREF                trackColor,
                               COLORREF                thumbColor,
                               COLORREF                thumbActiveColor,
                               bool                    expanded,
                               bool                    dragging) noexcept;
};

} // namespace tasknotes::ui
