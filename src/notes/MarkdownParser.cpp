#include "tasknotes/notes/MarkdownParser.h"

#include <algorithm>
#include <cwctype>

namespace tasknotes::notes {

namespace {

struct LineSlice {
    size_t start = 0;
    size_t end   = 0; // Exclusive, excluding '\n'
};

bool IsHorizSpace(wchar_t ch) noexcept {
    return ch == L' ' || ch == L'\t';
}

bool IsWordChar(wchar_t ch) noexcept {
    return std::iswalnum(static_cast<wint_t>(ch)) != 0 || ch == L'_';
}

std::wstring TrimHoriz(const std::wstring& s) {
    size_t a = 0;
    size_t b = s.size();
    while (a < b && IsHorizSpace(s[a])) ++a;
    while (b > a && IsHorizSpace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::vector<LineSlice> SplitLines(const std::wstring& text) {
    std::vector<LineSlice> lines;
    size_t                 pos = 0;
    const size_t           n   = text.size();
    while (pos <= n) {
        const size_t nl  = text.find(L'\n', pos);
        const size_t end = (nl == std::wstring::npos) ? n : nl;
        lines.push_back({pos, end});
        if (nl == std::wstring::npos) {
            break;
        }
        pos = nl + 1;
    }
    return lines;
}

// Counts up to 3 leading spaces; returns index after leading spaces, or npos if >= 4 spaces.
size_t SkipIndent3(const std::wstring& text, size_t start, size_t end) noexcept {
    size_t i = start;
    while (i < end && i - start < 3 && text[i] == L' ') {
        ++i;
    }
    if (i < end && (text[i] == L' ' || text[i] == L'\t')) {
        return std::wstring::npos;
    }
    return i;
}

// Detects opening/closing code fence (``` or ~~~). Returns fence length (0 if not a fence).
size_t DetectFence(const std::wstring& text,
                   size_t              start,
                   size_t              end,
                   wchar_t&            outChar,
                   bool                mustBeClosingOnly = false) noexcept {
    const size_t p = SkipIndent3(text, start, end);
    if (p == std::wstring::npos || p >= end) {
        return 0;
    }
    const wchar_t ch = text[p];
    if (ch != L'`' && ch != L'~') {
        return 0;
    }
    size_t q = p;
    while (q < end && text[q] == ch) {
        ++q;
    }
    const size_t len = q - p;
    if (len < 3) {
        return 0;
    }
    if (mustBeClosingOnly) {
        for (size_t k = q; k < end; ++k) {
            if (!IsHorizSpace(text[k])) {
                return 0;
            }
        }
    } else if (ch == L'`') {
        // CommonMark: backtick info string cannot contain backticks
        for (size_t k = q; k < end; ++k) {
            if (text[k] == L'`') {
                return 0;
            }
        }
    }
    outChar = ch;
    return len;
}

// Returns ATX heading level 1..6 (0 if not ATX heading).
// outContentStart points to the first char after "# ", outTrailingHashStart points to optional " ###".
int DetectAtxHeading(const std::wstring& text,
                     size_t              start,
                     size_t              end,
                     size_t&             outContentStart,
                     size_t&             outTrailingHashStart) noexcept {
    const size_t p = SkipIndent3(text, start, end);
    if (p == std::wstring::npos || p >= end || text[p] != L'#') {
        return 0;
    }
    size_t q = p;
    while (q < end && text[q] == L'#' && (q - p) < 7) {
        ++q;
    }
    const int level = static_cast<int>(q - p);
    if (level < 1 || level > 6) {
        return 0;
    }
    if (q >= end || !IsHorizSpace(text[q])) {
        return 0;
    }
    while (q < end && IsHorizSpace(text[q])) {
        ++q;
    }
    outContentStart      = q;
    outTrailingHashStart = end;

    // Detect optional closing sequence: space/tab followed by one or more '#' + optional spaces
    size_t t = end;
    while (t > q && IsHorizSpace(text[t - 1])) {
        --t;
    }
    size_t hashEnd = t;
    while (t > q && text[t - 1] == L'#') {
        --t;
    }
    if (t < hashEnd && t > q && IsHorizSpace(text[t - 1])) {
        while (t > q && IsHorizSpace(text[t - 1])) {
            --t;
        }
        outTrailingHashStart = t;
    }
    return level;
}

// Returns 1 for "==+" (Setext H1), 2 for "---+" (Setext H2), or 0.
int DetectSetextUnderline(const std::wstring& text, size_t start, size_t end) noexcept {
    const size_t p = SkipIndent3(text, start, end);
    if (p == std::wstring::npos || p >= end) {
        return 0;
    }
    const wchar_t ch = text[p];
    if (ch != L'=' && ch != L'-') {
        return 0;
    }
    size_t q = p;
    while (q < end && text[q] == ch) {
        ++q;
    }
    const size_t count = q - p;
    if ((ch == L'=' && count < 2) || (ch == L'-' && count < 3)) {
        return 0;
    }
    while (q < end && IsHorizSpace(text[q])) {
        ++q;
    }
    if (q != end) {
        return 0;
    }
    return (ch == L'=') ? 1 : 2;
}

bool IsHorizontalRule(const std::wstring& text, size_t start, size_t end) noexcept {
    const size_t p = SkipIndent3(text, start, end);
    if (p == std::wstring::npos || p >= end) {
        return false;
    }
    const wchar_t ch = text[p];
    if (ch != L'-' && ch != L'*' && ch != L'_') {
        return false;
    }
    size_t count = 0;
    for (size_t i = p; i < end; ++i) {
        if (text[i] == ch) {
            ++count;
        } else if (!IsHorizSpace(text[i])) {
            return false;
        }
    }
    return count >= 3;
}

bool IsBlankLine(const std::wstring& text, size_t start, size_t end) noexcept {
    for (size_t i = start; i < end; ++i) {
        if (!IsHorizSpace(text[i])) {
            return false;
        }
    }
    return true;
}

bool StartsListOrQuote(const std::wstring& text, size_t start, size_t end) noexcept {
    size_t p = start;
    while (p < end && IsHorizSpace(text[p])) ++p;
    if (p >= end) return false;
    if (text[p] == L'>') return true;
    if ((text[p] == L'-' || text[p] == L'*' || text[p] == L'+') && p + 1 < end &&
        IsHorizSpace(text[p + 1])) {
        return true;
    }
    size_t d = p;
    while (d < end && text[d] >= L'0' && text[d] <= L'9') ++d;
    if (d > p && d + 1 < end && (text[d] == L'.' || text[d] == L')') &&
        IsHorizSpace(text[d + 1])) {
        return true;
    }
    return false;
}

void AddSpan(std::vector<MarkdownSpan>& out, size_t start, size_t len, MarkdownSpanKind kind) {
    if (len > 0) {
        out.push_back({start, len, kind});
    }
}

void ParseInlineRange(const std::wstring&        text,
                      size_t                     start,
                      size_t                     end,
                      std::vector<MarkdownSpan>& inlineOut,
                      std::vector<MarkdownSpan>& markerOut) {
    size_t i = start;
    while (i < end) {
        const wchar_t ch = text[i];

        // Backslash escape: skip escaped ASCII punctuation
        if (ch == L'\\' && i + 1 < end && !std::iswalnum(static_cast<wint_t>(text[i + 1])) &&
            !IsHorizSpace(text[i + 1])) {
            AddSpan(markerOut, i, 1, MarkdownSpanKind::SyntaxMarker);
            i += 2;
            continue;
        }

        // Inline code: `...` or ``...``
        if (ch == L'`') {
            size_t ticks = 0;
            while (i + ticks < end && text[i + ticks] == L'`') {
                ++ticks;
            }
            const size_t openEnd = i + ticks;
            size_t       closeAt = std::wstring::npos;
            for (size_t j = openEnd; j + ticks <= end; ++j) {
                if (text[j] == L'`') {
                    size_t run = 0;
                    while (j + run < end && text[j + run] == L'`') {
                        ++run;
                    }
                    if (run == ticks) {
                        closeAt = j;
                        break;
                    }
                    j += run - 1;
                }
            }
            if (closeAt != std::wstring::npos && closeAt > openEnd) {
                AddSpan(inlineOut, openEnd, closeAt - openEnd, MarkdownSpanKind::InlineCode);
                AddSpan(markerOut, i, ticks, MarkdownSpanKind::SyntaxMarker);
                AddSpan(markerOut, closeAt, ticks, MarkdownSpanKind::SyntaxMarker);
                i = closeAt + ticks;
                continue;
            }
            i = openEnd;
            continue;
        }

        // Inline link: [label](url)
        if (ch == L'[') {
            size_t closeBracket = std::wstring::npos;
            for (size_t j = i + 1; j < end; ++j) {
                if (text[j] == L'\\' && j + 1 < end) {
                    ++j;
                    continue;
                }
                if (text[j] == L']') {
                    closeBracket = j;
                    break;
                }
            }
            if (closeBracket != std::wstring::npos && closeBracket + 1 < end &&
                text[closeBracket + 1] == L'(') {
                size_t closeParen = std::wstring::npos;
                for (size_t j = closeBracket + 2; j < end; ++j) {
                    if (text[j] == L')') {
                        closeParen = j;
                        break;
                    }
                }
                if (closeParen != std::wstring::npos && closeBracket > i + 1) {
                    AddSpan(markerOut, i, 1, MarkdownSpanKind::SyntaxMarker);
                    AddSpan(inlineOut, i + 1, closeBracket - (i + 1), MarkdownSpanKind::LinkLabel);
                    AddSpan(markerOut, closeBracket, 2, MarkdownSpanKind::SyntaxMarker);
                    AddSpan(inlineOut,
                            closeBracket + 2,
                            closeParen - (closeBracket + 2),
                            MarkdownSpanKind::LinkUrl);
                    AddSpan(markerOut, closeParen, 1, MarkdownSpanKind::SyntaxMarker);
                    i = closeParen + 1;
                    continue;
                }
            }
        }

        // Strikethrough: ~~text~~
        if (ch == L'~' && i + 1 < end && text[i + 1] == L'~') {
            const size_t openEnd = i + 2;
            if (openEnd < end && !IsHorizSpace(text[openEnd])) {
                size_t closeAt = std::wstring::npos;
                for (size_t j = openEnd; j + 1 < end; ++j) {
                    if (text[j] == L'\\' && j + 1 < end) {
                        ++j;
                        continue;
                    }
                    if (text[j] == L'~' && text[j + 1] == L'~' && !IsHorizSpace(text[j - 1])) {
                        closeAt = j;
                        break;
                    }
                }
                if (closeAt != std::wstring::npos && closeAt > openEnd) {
                    AddSpan(inlineOut, openEnd, closeAt - openEnd, MarkdownSpanKind::Strikethrough);
                    AddSpan(markerOut, i, 2, MarkdownSpanKind::SyntaxMarker);
                    AddSpan(markerOut, closeAt, 2, MarkdownSpanKind::SyntaxMarker);
                    i = closeAt + 2;
                    continue;
                }
            }
        }

        // Emphasis / strong: ***, **, *, ___, __, _
        if (ch == L'*' || ch == L'_') {
            // Avoid matching underscores inside identifiers like foo_bar_baz
            if (ch == L'_' && i > start && IsWordChar(text[i - 1])) {
                ++i;
                continue;
            }
            size_t run = 0;
            while (i + run < end && text[i + run] == ch && run < 3) {
                ++run;
            }
            const size_t openEnd = i + run;
            if (openEnd < end && !IsHorizSpace(text[openEnd])) {
                size_t closeAt = std::wstring::npos;
                for (size_t j = openEnd; j + run <= end; ++j) {
                    if (text[j] == L'\\' && j + 1 < end) {
                        ++j;
                        continue;
                    }
                    if (text[j] == L'`') {
                        // Skip over inline code while scanning for closing delimiter
                        size_t t = 0;
                        while (j + t < end && text[j + t] == L'`') ++t;
                        size_t c = text.find(std::wstring(t, L'`'), j + t);
                        if (c != std::wstring::npos && c + t <= end) {
                            j = c + t - 1;
                            continue;
                        }
                    }
                    bool match = true;
                    for (size_t k = 0; k < run; ++k) {
                        if (text[j + k] != ch) {
                            match = false;
                            break;
                        }
                    }
                    if (match && j > openEnd && !IsHorizSpace(text[j - 1])) {
                        // For '_', require non-word char after closing delimiter
                        if (ch == L'_' && (j + run) < end && IsWordChar(text[j + run])) {
                            continue;
                        }
                        closeAt = j;
                        break;
                    }
                }
                if (closeAt != std::wstring::npos && closeAt > openEnd) {
                    const MarkdownSpanKind kind = (run == 3)
                                                      ? MarkdownSpanKind::BoldItalic
                                                      : ((run == 2) ? MarkdownSpanKind::Bold
                                                                    : MarkdownSpanKind::Italic);
                    AddSpan(inlineOut, openEnd, closeAt - openEnd, kind);
                    AddSpan(markerOut, i, run, MarkdownSpanKind::SyntaxMarker);
                    AddSpan(markerOut, closeAt, run, MarkdownSpanKind::SyntaxMarker);
                    // Allow nested formatting inside bold/italic (e.g., **bold `code`**)
                    ParseInlineRange(text, openEnd, closeAt, inlineOut, markerOut);
                    i = closeAt + run;
                    continue;
                }
            }
        }

        ++i;
    }
}

} // namespace

std::vector<MarkdownSpan> MarkdownParser::Parse(const std::wstring& lfText) {
    std::vector<MarkdownSpan> blockSpans;
    std::vector<MarkdownSpan> inlineSpans;
    std::vector<MarkdownSpan> markerSpans;

    if (lfText.empty()) {
        return blockSpans;
    }

    const auto lines     = SplitLines(lfText);
    bool       inFence   = false;
    wchar_t    fenceChar = 0;
    size_t     fenceLen  = 0;

    for (size_t li = 0; li < lines.size(); ++li) {
        const size_t s = lines[li].start;
        const size_t e = lines[li].end;

        if (inFence) {
            wchar_t      closeCh  = 0;
            const size_t closeLen = DetectFence(lfText, s, e, closeCh, true);
            if (closeLen >= fenceLen && closeCh == fenceChar) {
                AddSpan(blockSpans, s, e - s, MarkdownSpanKind::CodeBlock);
                AddSpan(markerSpans, s, e - s, MarkdownSpanKind::SyntaxMarker);
                inFence   = false;
                fenceChar = 0;
                fenceLen  = 0;
            } else {
                AddSpan(blockSpans, s, e - s, MarkdownSpanKind::CodeBlock);
            }
            continue;
        }

        // Opening code fence?
        {
            wchar_t      openCh  = 0;
            const size_t openLen = DetectFence(lfText, s, e, openCh, false);
            if (openLen >= 3) {
                inFence   = true;
                fenceChar = openCh;
                fenceLen  = openLen;
                AddSpan(blockSpans, s, e - s, MarkdownSpanKind::CodeBlock);
                AddSpan(markerSpans, s, e - s, MarkdownSpanKind::SyntaxMarker);
                continue;
            }
        }

        if (IsBlankLine(lfText, s, e)) {
            continue;
        }

        // ATX heading (# .. ######)
        {
            size_t    contentStart      = 0;
            size_t    trailingHashStart = 0;
            const int level             = DetectAtxHeading(
                lfText, s, e, contentStart, trailingHashStart);
            if (level > 0) {
                const MarkdownSpanKind hKind = (level == 1)
                                                   ? MarkdownSpanKind::Heading1
                                                   : ((level == 2) ? MarkdownSpanKind::Heading2
                                                                   : MarkdownSpanKind::Heading3);
                AddSpan(blockSpans, s, e - s, hKind);
                AddSpan(markerSpans, s, contentStart - s, MarkdownSpanKind::SyntaxMarker);
                if (trailingHashStart < e) {
                    AddSpan(markerSpans,
                            trailingHashStart,
                            e - trailingHashStart,
                            MarkdownSpanKind::SyntaxMarker);
                }
                ParseInlineRange(lfText, contentStart, trailingHashStart, inlineSpans, markerSpans);
                continue;
            }
        }

        // Setext heading: non-list, non-quote, non-HR line followed by === or ---
        if (li + 1 < lines.size() && !StartsListOrQuote(lfText, s, e) &&
            !IsHorizontalRule(lfText, s, e)) {
            const int setext =
                DetectSetextUnderline(lfText, lines[li + 1].start, lines[li + 1].end);
            if (setext > 0) {
                const MarkdownSpanKind hKind =
                    (setext == 1) ? MarkdownSpanKind::Heading1 : MarkdownSpanKind::Heading2;
                AddSpan(blockSpans, s, e - s, hKind);
                ParseInlineRange(lfText, s, e, inlineSpans, markerSpans);
                AddSpan(markerSpans,
                        lines[li + 1].start,
                        lines[li + 1].end - lines[li + 1].start,
                        MarkdownSpanKind::SyntaxMarker);
                ++li; // Consume underline row
                continue;
            }
        }

        // Horizontal rule (---, ***, ___)
        if (IsHorizontalRule(lfText, s, e)) {
            AddSpan(blockSpans, s, e - s, MarkdownSpanKind::HorizontalRule);
            continue;
        }

        // Blockquote (> ...)
        {
            const size_t p = SkipIndent3(lfText, s, e);
            if (p != std::wstring::npos && p < e && lfText[p] == L'>') {
                size_t q = p;
                while (q < e && (lfText[q] == L'>' || IsHorizSpace(lfText[q]))) {
                    if (lfText[q] == L'>') {
                        ++q;
                        if (q < e && IsHorizSpace(lfText[q])) {
                            ++q;
                        }
                    } else {
                        break;
                    }
                }
                AddSpan(markerSpans, p, q - p, MarkdownSpanKind::SyntaxMarker);
                AddSpan(blockSpans, q, e - q, MarkdownSpanKind::Blockquote);
                ParseInlineRange(lfText, q, e, inlineSpans, markerSpans);
                continue;
            }
        }

        // Unordered list (- / * / +) and task checklists (- [ ] / - [x])
        {
            size_t p = s;
            while (p < e && IsHorizSpace(lfText[p])) ++p;
            if (p + 1 < e && (lfText[p] == L'-' || lfText[p] == L'*' || lfText[p] == L'+') &&
                IsHorizSpace(lfText[p + 1])) {
                const size_t afterBullet = p + 2;
                if (afterBullet + 3 <= e && lfText[afterBullet] == L'[' &&
                    (lfText[afterBullet + 1] == L' ' || lfText[afterBullet + 1] == L'x' ||
                     lfText[afterBullet + 1] == L'X') &&
                    lfText[afterBullet + 2] == L']' &&
                    (afterBullet + 3 == e || IsHorizSpace(lfText[afterBullet + 3]))) {
                    const bool   checked   = (lfText[afterBullet + 1] != L' ');
                    const size_t boxEnd    = afterBullet + 3;
                    const size_t textStart = (boxEnd < e) ? boxEnd + 1 : boxEnd;
                    AddSpan(blockSpans,
                            p,
                            boxEnd - p,
                            checked ? MarkdownSpanKind::TaskChecked
                                    : MarkdownSpanKind::TaskUnchecked);
                    if (checked && textStart < e) {
                        AddSpan(blockSpans, textStart, e - textStart, MarkdownSpanKind::TaskDoneText);
                    }
                    ParseInlineRange(lfText, textStart, e, inlineSpans, markerSpans);
                    continue;
                }
                AddSpan(blockSpans, p, 1, MarkdownSpanKind::ListMarker);
                ParseInlineRange(lfText, afterBullet, e, inlineSpans, markerSpans);
                continue;
            }

            // Ordered list (1. or 1))
            size_t d = p;
            while (d < e && lfText[d] >= L'0' && lfText[d] <= L'9') ++d;
            if (d > p && d + 1 < e && (lfText[d] == L'.' || lfText[d] == L')') &&
                IsHorizSpace(lfText[d + 1])) {
                AddSpan(blockSpans, p, (d - p) + 1, MarkdownSpanKind::ListMarker);
                ParseInlineRange(lfText, d + 2, e, inlineSpans, markerSpans);
                continue;
            }
        }

        // Plain paragraph line
        ParseInlineRange(lfText, s, e, inlineSpans, markerSpans);
    }

    std::vector<MarkdownSpan> all;
    all.reserve(blockSpans.size() + inlineSpans.size() + markerSpans.size());
    all.insert(all.end(), blockSpans.begin(), blockSpans.end());
    all.insert(all.end(), inlineSpans.begin(), inlineSpans.end());
    all.insert(all.end(), markerSpans.begin(), markerSpans.end());
    return all;
}

std::wstring MarkdownParser::StripInlineSyntax(const std::wstring& line) {
    if (line.empty()) {
        return {};
    }

    std::vector<MarkdownSpan> inlineSpans;
    std::vector<MarkdownSpan> markerSpans;
    ParseInlineRange(line, 0, line.size(), inlineSpans, markerSpans);

    // Mask out SyntaxMarker and LinkUrl characters so [label](url) -> label, **bold** -> bold
    std::vector<bool> drop(line.size(), false);
    for (const auto& sp : markerSpans) {
        for (size_t k = sp.start; k < std::min(line.size(), sp.start + sp.length); ++k) {
            drop[k] = true;
        }
    }
    for (const auto& sp : inlineSpans) {
        if (sp.kind == MarkdownSpanKind::LinkUrl) {
            for (size_t k = sp.start; k < std::min(line.size(), sp.start + sp.length); ++k) {
                drop[k] = true;
            }
        }
    }

    std::wstring out;
    out.reserve(line.size());
    for (size_t i = 0; i < line.size(); ++i) {
        if (!drop[i]) {
            out.push_back(line[i]);
        }
    }
    return TrimHoriz(out);
}

std::wstring MarkdownParser::ExtractPrimaryHeading(const std::wstring& lfText) {
    if (lfText.empty()) {
        return {};
    }

    const auto lines     = SplitLines(lfText);
    bool       inFence   = false;
    wchar_t    fenceChar = 0;
    size_t     fenceLen  = 0;

    for (size_t li = 0; li < lines.size(); ++li) {
        const size_t s = lines[li].start;
        const size_t e = lines[li].end;

        if (inFence) {
            wchar_t      closeCh  = 0;
            const size_t closeLen = DetectFence(lfText, s, e, closeCh, true);
            if (closeLen >= fenceLen && closeCh == fenceChar) {
                inFence   = false;
                fenceChar = 0;
                fenceLen  = 0;
            }
            continue;
        }

        {
            wchar_t      openCh  = 0;
            const size_t openLen = DetectFence(lfText, s, e, openCh, false);
            if (openLen >= 3) {
                inFence   = true;
                fenceChar = openCh;
                fenceLen  = openLen;
                continue;
            }
        }

        if (IsBlankLine(lfText, s, e)) {
            continue;
        }

        // ATX Primary Heading (# Title)
        size_t contentStart      = 0;
        size_t trailingHashStart = 0;
        if (DetectAtxHeading(lfText, s, e, contentStart, trailingHashStart) == 1) {
            std::wstring cleaned =
                StripInlineSyntax(lfText.substr(contentStart, trailingHashStart - contentStart));
            if (!cleaned.empty()) {
                if (cleaned.size() > 120) {
                    cleaned.resize(120);
                }
                return cleaned;
            }
        }

        // Setext Primary Heading (Title\n===)
        if (li + 1 < lines.size() && !StartsListOrQuote(lfText, s, e) &&
            !IsHorizontalRule(lfText, s, e) &&
            DetectSetextUnderline(lfText, lines[li + 1].start, lines[li + 1].end) == 1) {
            std::wstring cleaned = StripInlineSyntax(lfText.substr(s, e - s));
            if (!cleaned.empty()) {
                if (cleaned.size() > 120) {
                    cleaned.resize(120);
                }
                return cleaned;
            }
        }
    }

    return {};
}

std::wstring MarkdownParser::StripMarkdownSyntax(const std::wstring& lfText) {
    if (lfText.empty()) {
        return {};
    }

    const auto   lines     = SplitLines(lfText);
    bool         inFence   = false;
    wchar_t      fenceChar = 0;
    size_t       fenceLen  = 0;
    std::wstring out;
    out.reserve(lfText.size());

    for (size_t li = 0; li < lines.size(); ++li) {
        const size_t s = lines[li].start;
        const size_t e = lines[li].end;

        if (inFence) {
            wchar_t      closeCh  = 0;
            const size_t closeLen = DetectFence(lfText, s, e, closeCh, true);
            if (closeLen >= fenceLen && closeCh == fenceChar) {
                inFence   = false;
                fenceChar = 0;
                fenceLen  = 0;
                continue;
            }
            const std::wstring raw = TrimHoriz(lfText.substr(s, e - s));
            if (!raw.empty()) {
                if (!out.empty()) out.push_back(L'\n');
                out += raw;
            }
            continue;
        }

        {
            wchar_t      openCh  = 0;
            const size_t openLen = DetectFence(lfText, s, e, openCh, false);
            if (openLen >= 3) {
                inFence   = true;
                fenceChar = openCh;
                fenceLen  = openLen;
                continue;
            }
        }

        if (IsBlankLine(lfText, s, e) || IsHorizontalRule(lfText, s, e)) {
            continue;
        }

        // Skip standalone Setext underlines
        if (li > 0 && DetectSetextUnderline(lfText, s, e) > 0) {
            continue;
        }

        size_t contentStart = s;
        size_t contentEnd   = e;

        size_t hStart = 0;
        size_t hEnd   = 0;
        if (DetectAtxHeading(lfText, s, e, hStart, hEnd) > 0) {
            contentStart = hStart;
            contentEnd   = hEnd;
        } else {
            size_t p = s;
            while (p < e && IsHorizSpace(lfText[p])) ++p;
            while (p < e && lfText[p] == L'>') {
                ++p;
                while (p < e && IsHorizSpace(lfText[p])) ++p;
            }
            if (p + 1 < e && (lfText[p] == L'-' || lfText[p] == L'*' || lfText[p] == L'+') &&
                IsHorizSpace(lfText[p + 1])) {
                p += 2;
                if (p + 3 <= e && lfText[p] == L'[' &&
                    (lfText[p + 1] == L' ' || lfText[p + 1] == L'x' || lfText[p + 1] == L'X') &&
                    lfText[p + 2] == L']') {
                    p += 3;
                    while (p < e && IsHorizSpace(lfText[p])) ++p;
                }
            } else {
                size_t d = p;
                while (d < e && lfText[d] >= L'0' && lfText[d] <= L'9') ++d;
                if (d > p && d + 1 < e && (lfText[d] == L'.' || lfText[d] == L')') &&
                    IsHorizSpace(lfText[d + 1])) {
                    p = d + 2;
                }
            }
            contentStart = p;
        }

        const std::wstring cleaned =
            StripInlineSyntax(lfText.substr(contentStart, contentEnd - contentStart));
        if (!cleaned.empty()) {
            if (!out.empty()) out.push_back(L'\n');
            out += cleaned;
        }
    }

    return out;
}

std::wstring MarkdownParser::ToggleInlineWrap(const std::wstring& lfText,
                                              size_t              selStart,
                                              size_t              selEnd,
                                              const std::wstring& marker,
                                              size_t&             outNewStart,
                                              size_t&             outNewEnd) {
    const size_t n = lfText.size();
    selStart       = std::min(selStart, n);
    selEnd         = std::min(selEnd, n);
    if (selStart > selEnd) {
        std::swap(selStart, selEnd);
    }

    const size_t mLen = marker.size();
    if (mLen == 0) {
        outNewStart = selStart;
        outNewEnd   = selEnd;
        return lfText;
    }

    // Case 1: Markers sit immediately outside [selStart, selEnd) -> unwrap
    if (selStart >= mLen && selEnd + mLen <= n &&
        lfText.compare(selStart - mLen, mLen, marker) == 0 &&
        lfText.compare(selEnd, mLen, marker) == 0) {
        std::wstring result = lfText.substr(0, selStart - mLen) +
                              lfText.substr(selStart, selEnd - selStart) +
                              lfText.substr(selEnd + mLen);
        outNewStart = selStart - mLen;
        outNewEnd   = selEnd - mLen;
        return result;
    }

    // Case 2: Markers sit inside [selStart, selEnd) -> unwrap
    if (selEnd - selStart >= 2 * mLen &&
        lfText.compare(selStart, mLen, marker) == 0 &&
        lfText.compare(selEnd - mLen, mLen, marker) == 0) {
        std::wstring result = lfText.substr(0, selStart) +
                              lfText.substr(selStart + mLen, (selEnd - selStart) - 2 * mLen) +
                              lfText.substr(selEnd);
        outNewStart = selStart;
        outNewEnd   = selEnd - 2 * mLen;
        return result;
    }

    // Case 3: Wrap selection (or insert empty pair with caret inside)
    std::wstring result = lfText.substr(0, selStart) + marker +
                          lfText.substr(selStart, selEnd - selStart) + marker +
                          lfText.substr(selEnd);
    outNewStart = selStart + mLen;
    outNewEnd   = selEnd + mLen;
    return result;
}

std::wstring MarkdownParser::ToggleHeadingLevel(const std::wstring& lfText,
                                                size_t              caretPos,
                                                int                 level,
                                                size_t&             outNewCaret) {
    level          = std::clamp(level, 1, 6);
    const size_t n = lfText.size();
    caretPos       = std::min(caretPos, n);

    const size_t prevNl    = (caretPos > 0) ? lfText.rfind(L'\n', caretPos - 1) : std::wstring::npos;
    const size_t lineStart = (prevNl == std::wstring::npos) ? 0 : (prevNl + 1);
    const size_t nextNl    = lfText.find(L'\n', lineStart);
    const size_t lineEnd   = (nextNl == std::wstring::npos) ? n : nextNl;

    size_t    existingContentStart = lineStart;
    size_t    unusedTrailing       = lineEnd;
    const int existingLevel        = DetectAtxHeading(
        lfText, lineStart, lineEnd, existingContentStart, unusedTrailing);

    if (existingLevel == level) {
        // Toggle off existing heading of the same level
        const size_t removed = existingContentStart - lineStart;
        std::wstring result  = lfText.substr(0, lineStart) + lfText.substr(existingContentStart);
        outNewCaret          = (caretPos >= existingContentStart) ? (caretPos - removed) : lineStart;
        return result;
    }

    const std::wstring prefix(static_cast<size_t>(level), L'#');
    const std::wstring fullPrefix = prefix + L" ";

    if (existingLevel > 0) {
        // Replace existing heading prefix with new level
        const size_t oldPrefixLen = existingContentStart - lineStart;
        std::wstring result =
            lfText.substr(0, lineStart) + fullPrefix + lfText.substr(existingContentStart);
        if (caretPos >= existingContentStart) {
            outNewCaret = caretPos - oldPrefixLen + fullPrefix.size();
        } else {
            outNewCaret = lineStart + fullPrefix.size();
        }
        return result;
    }

    // Prepend heading prefix at line start
    std::wstring result = lfText.substr(0, lineStart) + fullPrefix + lfText.substr(lineStart);
    outNewCaret         = caretPos + fullPrefix.size();
    return result;
}

} // namespace tasknotes::notes
