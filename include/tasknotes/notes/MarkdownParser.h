#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace tasknotes::notes {

enum class MarkdownSpanKind {
    Heading1 = 0,
    Heading2,
    Heading3,
    Bold,
    Italic,
    BoldItalic,
    Strikethrough,
    InlineCode,
    CodeBlock,
    LinkLabel,
    LinkUrl,
    Blockquote,
    ListMarker,
    TaskUnchecked,
    TaskChecked,
    TaskDoneText,
    HorizontalRule,
    SyntaxMarker
};

// Character range in LF-normalized UTF-16 text (matches Win32 RichEdit CHARRANGE offsets 1-to-1).
struct MarkdownSpan {
    size_t           start  = 0;
    size_t           length = 0;
    MarkdownSpanKind kind   = MarkdownSpanKind::SyntaxMarker;
};

// Pure, zero-dependency Markdown parser, H1 heading extractor, preview cleaner,
// and formatting shortcut helper for Notes Pages.
class MarkdownParser {
public:
    // Parses LF-normalized Markdown into layered styling spans (block -> inline -> syntax markers).
    static std::vector<MarkdownSpan> Parse(const std::wstring& lfText);

    // Extracts the first Primary Heading (ATX '# Title' or Setext 'Title\n===') outside
    // fenced code blocks, with inline Markdown syntax stripped. Returns empty if absent.
    static std::wstring ExtractPrimaryHeading(const std::wstring& lfText);

    // Strips Markdown block and inline syntax markers for clean plain-text previews.
    static std::wstring StripMarkdownSyntax(const std::wstring& lfText);

    // Strips inline Markdown markers (**, __, *, _, ~~, `, [label](url)) from a single line.
    static std::wstring StripInlineSyntax(const std::wstring& line);

    // Wraps or unwraps [selStart, selEnd) with an inline marker (e.g., "**", "*", "`", "~~").
    static std::wstring ToggleInlineWrap(const std::wstring& lfText,
                                         size_t              selStart,
                                         size_t              selEnd,
                                         const std::wstring& marker,
                                         size_t&             outNewStart,
                                         size_t&             outNewEnd);

    // Toggles or switches the ATX heading level (1..6) on the line containing caretPos.
    static std::wstring ToggleHeadingLevel(const std::wstring& lfText,
                                           size_t              caretPos,
                                           int                 level,
                                           size_t&             outNewCaret);
};

} // namespace tasknotes::notes
