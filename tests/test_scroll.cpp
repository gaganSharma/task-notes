#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/ScrollHelper.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {

int gScrollFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gScrollFailures;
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

    COLORREF PixelAt(int x, int y) const noexcept {
        const uint32_t bgra = pixels[y * width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    }
};

} // namespace

int RunScrollTests() {
    using namespace tasknotes::ui;
    gScrollFailures = 0;

    const RECT vp{0, 20, 240, 220}; // viewportH = 200

    // 1. Scrollbar hidden when content fits viewport
    const auto fitM = ScrollHelper::ComputeMetrics(vp, 180, 0, 96, false);
    ExpectTrue(!fitM.visible && fitM.maxScroll == 0, "Scroll_HiddenWhenContentFits");

    // 2. Scrollbar visible & expands cleanly when hovered/dragging
    const auto idleM = ScrollHelper::ComputeMetrics(vp, 800, 0, 96, false);
    const auto expM  = ScrollHelper::ComputeMetrics(vp, 800, 0, 96, true);
    ExpectTrue(idleM.visible && idleM.maxScroll == 600, "Scroll_VisibleWhenOverflowing");
    ExpectTrue((idleM.trackHitRect.right - idleM.trackHitRect.left) == 12,
               "Scroll_Generous12pxHitTrackAt96Dpi");
    ExpectTrue((expM.thumbDrawRect.right - expM.thumbDrawRect.left) >
                   (idleM.thumbDrawRect.right - idleM.thumbDrawRect.left),
               "Scroll_ThumbExpandsOnHover");

    // 3. Precision Touchpad sub-notch deltas NEVER drop to zero
    ScrollState tp{};
    bool        everyTickMoved = true;
    for (int i = 0; i < 10; ++i) {
        const auto r = ScrollHelper::ApplyWheelDelta(tp, -12, 200, 800, 96, 3);
        if (!r.changed || r.needAnimation) {
            everyTickMoved = false;
        }
    }
    ExpectTrue(everyTickMoved && tp.offset == 54 && tp.targetOffset == 54,
               "Scroll_PrecisionTouchpadSubNotchMovesSmoothlyToExact54px");

    // 4. Tiny micro-delta (-1) accumulates cleanly without getting stuck
    ScrollState micro{};
    for (int i = 0; i < 5; ++i) {
        ScrollHelper::ApplyWheelDelta(micro, -1, 200, 800, 96, 3);
    }
    ExpectTrue(micro.offset > 0, "Scroll_MicroDeltaAccumulatesWithoutSticking");

    // 5. Reversing direction clears fractional remainder immediately
    ScrollState rev{};
    ScrollHelper::ApplyWheelDelta(rev, -10, 200, 800, 96, 3);
    const int afterDown = rev.offset;
    ScrollHelper::ApplyWheelDelta(rev, +10, 200, 800, 96, 3);
    ExpectTrue(rev.offset < afterDown && rev.offset == 0,
               "Scroll_DirectionReversalHasNoStickyLag");

    // 6. Discrete stepped mouse wheel (-120) eases smoothly to exact target
    ScrollState mouse{};
    const auto  w1 = ScrollHelper::ApplyWheelDelta(mouse, -120, 200, 800, 96, 3);
    ExpectTrue(w1.changed && w1.needAnimation && mouse.targetOffset == 54 &&
                   mouse.offset > 0 && mouse.offset < 54,
               "Scroll_DiscreteWheelStartsEaseOutImmediately");
    int ticks = 0;
    while (ScrollHelper::StepAnimation(mouse, 200, 800) && ticks < 30) {
        ++ticks;
    }
    ExpectTrue(ticks < 20 && mouse.offset == 54, "Scroll_SmoothAnimationConvergesToExactTarget");

    // 7. Boundary clamping clears remainder at bottom and top
    ScrollState edge{};
    ScrollHelper::ApplyWheelDelta(edge, -12000, 200, 800, 96, 3);
    while (ScrollHelper::StepAnimation(edge, 200, 800)) {}
    ExpectTrue(edge.offset == 600 && edge.wheelRemainder == 0, "Scroll_ClampsAtMaxScroll");
    ScrollHelper::ApplyWheelDelta(edge, +12000, 200, 800, 96, 3);
    while (ScrollHelper::StepAnimation(edge, 200, 800)) {}
    ExpectTrue(edge.offset == 0 && edge.wheelRemainder == 0, "Scroll_ClampsAtZero");

    // 8. Scrollbar thumb drag reaches exact top (even with negative Y), mid, and bottom
    ScrollState drag{};
    const auto  mTop   = ScrollHelper::ComputeMetrics(vp, 800, 0, 96, true);
    const int   thumbX = (mTop.trackHitRect.left + mTop.trackHitRect.right) / 2;
    const int   thumbY = (mTop.thumbDrawRect.top + mTop.thumbDrawRect.bottom) / 2;
    ExpectTrue(ScrollHelper::HitTest(thumbX, thumbY, mTop) == ScrollbarHit::Thumb,
               "Scroll_HitTestIdentifiesThumb");
    ExpectTrue(ScrollHelper::BeginDrag(drag, thumbX, thumbY, mTop) && drag.dragging,
               "Scroll_BeginDragOnThumb");

    ExpectTrue(ScrollHelper::UpdateDrag(drag, 5000, mTop) && drag.offset == 600,
               "Scroll_ThumbDragPastBottomReachesExactMaxScroll");
    ExpectTrue(ScrollHelper::UpdateDrag(drag, -200, mTop) && drag.offset == 0,
               "Scroll_ThumbDragAboveTopReachesExactZero");

    const int midY = (vp.top + vp.bottom) / 2;
    ScrollHelper::UpdateDrag(drag, midY, mTop);
    ExpectTrue(std::abs(drag.offset - 300) <= 5, "Scroll_ThumbDragMidpointAccurate");
    ScrollHelper::EndDrag(drag);
    ExpectTrue(!drag.dragging, "Scroll_EndDragClearsState");

    // 9. Clicking empty track jumps thumb to cursor and immediately enters drag
    ScrollState trackClick{};
    const int   belowY = vp.bottom - 10;
    ExpectTrue(ScrollHelper::HitTest(thumbX, belowY, mTop) == ScrollbarHit::TrackBelow,
               "Scroll_HitTestIdentifiesTrackBelow");
    ExpectTrue(ScrollHelper::BeginDrag(trackClick, thumbX, belowY, mTop) &&
                   trackClick.dragging && trackClick.offset > 400,
               "Scroll_TrackClickJumpsAndStartsDrag");

    // 10. Direct pixel scroll (touchscreen pan / WM_VSCROLL)
    ScrollState pan{};
    ExpectTrue(ScrollHelper::ScrollByPixels(pan, 75, 200, 800) && pan.offset == 75 &&
                   pan.targetOffset == 75,
               "Scroll_DirectPixelPanUpdatesOffset");

    // 11. Headless Fluent scrollbar paint verification
    DibSurface surf(240, 240);
    const COLORREF activeCol = RGB(96, 205, 255);
    ScrollHelper::PaintScrollbar(
        surf.dc, mTop, RGB(46, 46, 50), RGB(104, 106, 112), activeCol, true, true);
    const int drawCx = (mTop.thumbDrawRect.left + mTop.thumbDrawRect.right) / 2;
    const int drawCy = (mTop.thumbDrawRect.top + mTop.thumbDrawRect.bottom) / 2;
    ExpectTrue(surf.PixelAt(drawCx, drawCy) == activeCol,
               "Scroll_PaintScrollbarRendersActiveThumb");

    return gScrollFailures;
}
