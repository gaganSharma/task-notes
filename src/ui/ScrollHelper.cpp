#include "tasknotes/ui/ScrollHelper.h"

#include <algorithm>
#include <cstdlib>

namespace tasknotes::ui {

namespace {

int ScaleByDpi(int baseValue, int dpi) noexcept {
    const int effectiveDpi = (dpi > 0) ? dpi : constants::kBaseDpi;
    return (baseValue * effectiveDpi + (constants::kBaseDpi / 2)) / constants::kBaseDpi;
}

bool PointInRect(int x, int y, const RECT& r) noexcept {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

void DrawPill(HDC dc, const RECT& r, COLORREF color) noexcept {
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) {
        return;
    }
    const int radius = std::min(w, h);
    HBRUSH    brush  = CreateSolidBrush(color);
    HPEN      pen    = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ   oldBr  = SelectObject(dc, brush);
    HGDIOBJ   oldPen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBr);
    DeleteObject(pen);
    DeleteObject(brush);
}

} // namespace

int ScrollHelper::TrackHitWidthPx(int dpi) noexcept {
    return ScaleByDpi(12, dpi);
}

ScrollbarMetrics ScrollHelper::ComputeMetrics(const RECT& viewport,
                                              int         contentHeight,
                                              int         scrollOffset,
                                              int         dpi,
                                              bool        expanded) noexcept {
    ScrollbarMetrics m{};
    m.viewportH = std::max<int>(0, viewport.bottom - viewport.top);
    m.contentH  = std::max<int>(0, contentHeight);

    if (m.viewportH <= 16 || m.contentH <= m.viewportH) {
        return m;
    }

    m.visible   = true;
    m.maxScroll = m.contentH - m.viewportH;

    const int clamped   = std::clamp(scrollOffset, 0, m.maxScroll);
    const int hitW      = std::min<int>(TrackHitWidthPx(dpi), std::max<int>(4, viewport.right - viewport.left));
    const int drawW     = expanded ? ScaleByDpi(8, dpi) : ScaleByDpi(4, dpi);
    const int rightPad  = ScaleByDpi(1, dpi);
    const int drawRight = viewport.right - rightPad;
    const int drawLeft  = std::max<int>(viewport.left, drawRight - drawW);

    const int minThumbH = std::min<int>(m.viewportH / 2, ScaleByDpi(28, dpi));
    const int proportionalH =
        static_cast<int>((static_cast<int64_t>(m.viewportH) * m.viewportH) / m.contentH);
    const int thumbH      = std::clamp<int>(proportionalH, minThumbH, m.viewportH);
    const int trackTravel = std::max<int>(1, m.viewportH - thumbH);
    const int thumbTop    = viewport.top +
                            static_cast<int>(
                                (static_cast<int64_t>(trackTravel) * clamped + (m.maxScroll / 2)) /
                                m.maxScroll);

    m.trackHitRect  = {viewport.right - hitW, viewport.top, viewport.right, viewport.bottom};
    m.trackDrawRect = {drawLeft, viewport.top, drawRight, viewport.bottom};
    m.thumbDrawRect = {drawLeft, thumbTop, drawRight, thumbTop + thumbH};
    return m;
}

ScrollbarHit ScrollHelper::HitTest(int x, int y, const ScrollbarMetrics& m) noexcept {
    if (!m.visible || !PointInRect(x, y, m.trackHitRect)) {
        return ScrollbarHit::None;
    }
    if (y >= m.thumbDrawRect.top && y < m.thumbDrawRect.bottom) {
        return ScrollbarHit::Thumb;
    }
    return (y < m.thumbDrawRect.top) ? ScrollbarHit::TrackAbove : ScrollbarHit::TrackBelow;
}

int ScrollHelper::OffsetFromThumbTop(int desiredThumbTop, const ScrollbarMetrics& m) noexcept {
    if (!m.visible || m.maxScroll <= 0) {
        return 0;
    }
    const int thumbH      = m.thumbDrawRect.bottom - m.thumbDrawRect.top;
    const int trackTravel = std::max<int>(1, m.viewportH - thumbH);
    const int relY        = std::clamp<int>(desiredThumbTop - m.trackHitRect.top, 0, trackTravel);
    const int offset      = static_cast<int>(
        (static_cast<int64_t>(relY) * m.maxScroll + (trackTravel / 2)) / trackTravel);
    return std::clamp(offset, 0, m.maxScroll);
}

void ScrollHelper::ClampState(ScrollState& state, int viewportH, int contentH) noexcept {
    const int maxScroll = std::max(0, contentH - std::max(0, viewportH));
    state.offset        = std::clamp(state.offset, 0, maxScroll);
    state.targetOffset  = std::clamp(state.targetOffset, 0, maxScroll);
    if (maxScroll == 0) {
        state.wheelRemainder = 0;
        state.dragging       = false;
    }
}

int ScrollHelper::QuerySystemWheelScrollLines() noexcept {
    UINT lines = 3;
    if (SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0) != FALSE) {
        if (lines == WHEEL_PAGESCROLL) {
            return -1;
        }
        return std::clamp<int>(static_cast<int>(lines), 1, 10);
    }
    return 3;
}

ScrollWheelResult ScrollHelper::ApplyWheelDelta(ScrollState& state,
                                                int          rawWheelDelta,
                                                int          viewportH,
                                                int          contentH,
                                                int          dpi,
                                                int          scrollLines) noexcept {
    ScrollWheelResult res{};
    if (rawWheelDelta == 0 || viewportH <= 0 || contentH <= viewportH) {
        return res;
    }

    const int maxScroll = contentH - viewportH;
    ClampState(state, viewportH, contentH);

    const int effectiveLines = (scrollLines == 0) ? QuerySystemWheelScrollLines() : scrollLines;
    const int pxPerNotch     = (effectiveLines < 0)
                                   ? std::max(ScaleByDpi(48, dpi), (viewportH * 85) / 100)
                                   : (std::clamp(effectiveLines, 1, 10) * ScaleByDpi(18, dpi));

    // Reset accumulated fractional remainder immediately on direction reversal.
    if ((rawWheelDelta > 0 && state.wheelRemainder < 0) ||
        (rawWheelDelta < 0 && state.wheelRemainder > 0)) {
        state.wheelRemainder = 0;
    }

    const int64_t scaled = static_cast<int64_t>(rawWheelDelta) * pxPerNotch + state.wheelRemainder;
    const int     deltaPx = static_cast<int>(scaled / WHEEL_DELTA);
    state.wheelRemainder  = static_cast<int>(scaled % WHEEL_DELTA);

    // Sub-notch deltas (Precision Touchpad & high-res smooth mice) apply 1:1 immediately
    // because Windows already supplies smooth 60-120 Hz velocity & inertia curves.
    if (std::abs(rawWheelDelta) < WHEEL_DELTA) {
        const int prev     = state.offset;
        const int next     = std::clamp(state.offset - deltaPx, 0, maxScroll);
        state.offset       = next;
        state.targetOffset = next;
        if ((next == 0 && rawWheelDelta > 0) || (next == maxScroll && rawWheelDelta < 0)) {
            state.wheelRemainder = 0;
        }
        res.changed       = (next != prev);
        res.needAnimation = false;
        return res;
    }

    // Discrete stepped mouse wheel: accumulate targetOffset and ease smoothly at 60 FPS.
    const int nextTarget = std::clamp(state.targetOffset - deltaPx, 0, maxScroll);
    state.targetOffset   = nextTarget;
    if ((nextTarget == 0 && rawWheelDelta > 0) || (nextTarget == maxScroll && rawWheelDelta < 0)) {
        state.wheelRemainder = 0;
    }

    bool stepped      = false;
    res.needAnimation = StepAnimation(state, viewportH, contentH, &stepped);
    res.changed       = stepped;
    return res;
}

bool ScrollHelper::ScrollByPixels(ScrollState& state,
                                  int          deltaPx,
                                  int          viewportH,
                                  int          contentH) noexcept {
    if (deltaPx == 0 || viewportH <= 0 || contentH <= viewportH) {
        return false;
    }
    const int maxScroll = contentH - viewportH;
    const int prev      = state.offset;
    const int next      = std::clamp(state.offset + deltaPx, 0, maxScroll);
    state.offset        = next;
    state.targetOffset  = next;
    if (next == 0 || next == maxScroll) {
        state.wheelRemainder = 0;
    }
    return next != prev;
}

bool ScrollHelper::StepAnimation(ScrollState& state,
                                 int          viewportH,
                                 int          contentH,
                                 bool*        outChanged) noexcept {
    ClampState(state, viewportH, contentH);
    const int prev = state.offset;
    const int diff = state.targetOffset - state.offset;

    if (std::abs(diff) <= 1) {
        state.offset = state.targetOffset;
        if (outChanged != nullptr) {
            *outChanged = (state.offset != prev);
        }
        return false;
    }

    const int step = (diff > 0) ? std::max(1, (diff * 35 + 50) / 100)
                                : std::min(-1, (diff * 35 - 50) / 100);
    state.offset += step;
    if (outChanged != nullptr) {
        *outChanged = (state.offset != prev);
    }
    return state.offset != state.targetOffset;
}

bool ScrollHelper::BeginDrag(ScrollState&            state,
                             int                     mouseX,
                             int                     mouseY,
                             const ScrollbarMetrics& m) noexcept {
    const ScrollbarHit hit = HitTest(mouseX, mouseY, m);
    if (hit == ScrollbarHit::None) {
        return false;
    }

    state.dragging       = true;
    state.hovered        = true;
    state.wheelRemainder = 0;

    if (hit == ScrollbarHit::Thumb) {
        state.dragGrabOffsetY = mouseY - m.thumbDrawRect.top;
        state.targetOffset    = state.offset;
    } else {
        // Click on empty track jumps thumb center to cursor and enters immediate drag.
        const int thumbH      = m.thumbDrawRect.bottom - m.thumbDrawRect.top;
        state.dragGrabOffsetY = thumbH / 2;
        const int next        = OffsetFromThumbTop(mouseY - state.dragGrabOffsetY, m);
        state.offset          = next;
        state.targetOffset    = next;
    }
    return true;
}

bool ScrollHelper::UpdateDrag(ScrollState&            state,
                              int                     mouseY,
                              const ScrollbarMetrics& m) noexcept {
    if (!state.dragging || !m.visible) {
        return false;
    }
    const int prev       = state.offset;
    const int next       = OffsetFromThumbTop(mouseY - state.dragGrabOffsetY, m);
    state.offset         = next;
    state.targetOffset   = next;
    state.wheelRemainder = 0;
    return next != prev;
}

void ScrollHelper::EndDrag(ScrollState& state) noexcept {
    state.dragging = false;
}

void ScrollHelper::PaintScrollbar(HDC                     dc,
                                  const ScrollbarMetrics& m,
                                  COLORREF                trackColor,
                                  COLORREF                thumbColor,
                                  COLORREF                thumbActiveColor,
                                  bool                    expanded,
                                  bool                    dragging) noexcept {
    if (dc == nullptr || !m.visible) {
        return;
    }
    if (expanded || dragging) {
        DrawPill(dc, m.trackDrawRect, trackColor);
    }
    DrawPill(dc, m.thumbDrawRect, dragging ? thumbActiveColor : thumbColor);
}

} // namespace tasknotes::ui
