#include "tasknotes/core/Platform.h"
#include "tasknotes/notes/MarkdownParser.h"
#include "tasknotes/ui/NotesEditorControl.h"

#include <richedit.h>

#include <algorithm>
#include <iostream>
#include <string>

namespace {

int gMarkdownFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gMarkdownFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

bool HasSpan(const std::vector<tasknotes::notes::MarkdownSpan>& spans,
             tasknotes::notes::MarkdownSpanKind                 kind,
             const std::wstring&                                text,
             const std::wstring&                                expectedSubstr) {
    for (const auto& sp : spans) {
        if (sp.kind == kind && sp.start + sp.length <= text.size() &&
            text.substr(sp.start, sp.length) == expectedSubstr) {
            return true;
        }
    }
    return false;
}

bool HasAnySpanKind(const std::vector<tasknotes::notes::MarkdownSpan>& spans,
                    tasknotes::notes::MarkdownSpanKind                 kind) {
    return std::any_of(spans.begin(), spans.end(), [kind](const auto& sp) { return sp.kind == kind; });
}

} // namespace

int RunMarkdownTests() {
    using namespace tasknotes::notes;
    gMarkdownFailures = 0;

    // 1. Primary Heading (H1) extraction: ATX, Setext, inline stripping, fence skipping
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"# Project Roadmap\nDetails here") ==
                   L"Project Roadmap",
               "Markdown_ExtractPrimaryHeadingAtx");
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"\nIntro line\n## Subheading\n# **Q4** `Launch` [Plan](https://x)\n") ==
                   L"Q4 Launch Plan",
               "Markdown_ExtractPrimaryHeadingSkipsH2AndStripsInline");
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"# Trailing Hashes ###\nBody") ==
                   L"Trailing Hashes",
               "Markdown_ExtractPrimaryHeadingStripsTrailingHashes");
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"Main Spec\n=====\nBody") ==
                   L"Main Spec",
               "Markdown_ExtractPrimaryHeadingSetext");
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"```python\n# not a heading\n```\nBody only")
                   .empty(),
               "Markdown_ExtractPrimaryHeadingIgnoresCodeFence");
    ExpectTrue(MarkdownParser::ExtractPrimaryHeading(L"## Only H2\nParagraph text").empty(),
               "Markdown_ExtractPrimaryHeadingEmptyWhenAbsent");

    // 2. Span parsing across headings, inline emphasis, code, links, quotes, lists, tasks, HRs
    const std::wstring doc =
        L"# Primary Heading\n"
        L"## Sub Heading\n"
        L"### Deep Heading\n"
        L"Text with **bold**, *italic*, ***both***, ~~strike~~, `code`, and [Docs](https://example.com).\n"
        L"Keep my_var_name unstyled.\n"
        L"> Quoted wisdom\n"
        L"- Bullet item\n"
        L"- [ ] Open task\n"
        L"- [x] Done task\n"
        L"1. Numbered item\n"
        L"---\n"
        L"```cpp\n"
        L"# not heading\n"
        L"int *ptr = nullptr;\n"
        L"```\n";

    const auto spans = MarkdownParser::Parse(doc);
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Heading1, doc, L"# Primary Heading"),
               "Markdown_ParsesH1");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Heading2, doc, L"## Sub Heading"),
               "Markdown_ParsesH2");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Heading3, doc, L"### Deep Heading"),
               "Markdown_ParsesH3");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Bold, doc, L"bold"), "Markdown_ParsesBold");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Italic, doc, L"italic"), "Markdown_ParsesItalic");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::BoldItalic, doc, L"both"),
               "Markdown_ParsesBoldItalic");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Strikethrough, doc, L"strike"),
               "Markdown_ParsesStrikethrough");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::InlineCode, doc, L"code"),
               "Markdown_ParsesInlineCode");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::LinkLabel, doc, L"Docs") &&
                   HasSpan(spans, MarkdownSpanKind::LinkUrl, doc, L"https://example.com"),
               "Markdown_ParsesLink");
    ExpectTrue(!HasSpan(spans, MarkdownSpanKind::Italic, doc, L"var"),
               "Markdown_DoesNotItalicizeSnakeCase");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::Blockquote, doc, L"Quoted wisdom"),
               "Markdown_ParsesBlockquote");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::ListMarker, doc, L"-") &&
                   HasSpan(spans, MarkdownSpanKind::ListMarker, doc, L"1."),
               "Markdown_ParsesListMarkers");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::TaskUnchecked, doc, L"- [ ]") &&
                   HasSpan(spans, MarkdownSpanKind::TaskChecked, doc, L"- [x]") &&
                   HasSpan(spans, MarkdownSpanKind::TaskDoneText, doc, L"Done task"),
               "Markdown_ParsesTaskChecklist");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::HorizontalRule, doc, L"---"),
               "Markdown_ParsesHorizontalRule");
    ExpectTrue(HasSpan(spans, MarkdownSpanKind::CodeBlock, doc, L"# not heading") &&
                   !HasSpan(spans, MarkdownSpanKind::Heading1, doc, L"# not heading"),
               "Markdown_CodeFenceBlocksHeadingParsing");

    // 3. Setext heading spans
    const std::wstring setextDoc = L"Title Line\n===\nSection\n---\n";
    const auto         setextSp  = MarkdownParser::Parse(setextDoc);
    ExpectTrue(HasSpan(setextSp, MarkdownSpanKind::Heading1, setextDoc, L"Title Line") &&
                   HasSpan(setextSp, MarkdownSpanKind::Heading2, setextDoc, L"Section") &&
                   !HasAnySpanKind(setextSp, MarkdownSpanKind::HorizontalRule),
               "Markdown_ParsesSetextH1AndH2");

    // 4. StripMarkdownSyntax for clean sidebar previews
    const std::wstring cleaned = MarkdownParser::StripMarkdownSyntax(
        L"# **Sprint** Plan\n> Check [spec](https://x) and `code`\n- [x] Shipped");
    ExpectTrue(cleaned == L"Sprint Plan\nCheck spec and code\nShipped",
               "Markdown_StripMarkdownSyntaxCleansBlockAndInline");

    // 5. Formatting shortcut helpers (ToggleInlineWrap & ToggleHeadingLevel)
    size_t ns = 0;
    size_t ne = 0;
    const std::wstring wrapped =
        MarkdownParser::ToggleInlineWrap(L"hello world", 6, 11, L"**", ns, ne);
    ExpectTrue(wrapped == L"hello **world**" && ns == 8 && ne == 13,
               "Markdown_ToggleInlineWrapAddsMarkers");
    const std::wstring unwrapped =
        MarkdownParser::ToggleInlineWrap(wrapped, ns, ne, L"**", ns, ne);
    ExpectTrue(unwrapped == L"hello world" && ns == 6 && ne == 11,
               "Markdown_ToggleInlineWrapRemovesOuterMarkers");

    size_t nc = 0;
    const std::wstring h1 = MarkdownParser::ToggleHeadingLevel(L"first\nsecond", 8, 1, nc);
    ExpectTrue(h1 == L"first\n# second" && nc == 10, "Markdown_ToggleHeadingAddsH1");
    const std::wstring h2 = MarkdownParser::ToggleHeadingLevel(h1, nc, 2, nc);
    ExpectTrue(h2 == L"first\n## second" && nc == 11, "Markdown_ToggleHeadingSwitchesToH2");
    const std::wstring hOff = MarkdownParser::ToggleHeadingLevel(h2, nc, 2, nc);
    ExpectTrue(hOff == L"first\nsecond" && nc == 8, "Markdown_ToggleHeadingRemovesSameLevel");

    // 6. Live Win32 NotesEditorControl RichEdit Markdown styling & lossless plain-text GetText test
    HWND hiddenHost = CreateWindowExW(
        0, L"STATIC", L"", WS_POPUP, 0, 0, 400, 300, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ExpectTrue(hiddenHost != nullptr, "MarkdownEditor_CreateHiddenHost");
    if (hiddenHost != nullptr) {
        tasknotes::ui::NotesEditorControl editor;
        ExpectTrue(editor.Initialize(hiddenHost, GetModuleHandleW(nullptr), 4200),
                   "MarkdownEditor_InitializeSucceeds");
        editor.SetMarkdownEnabled(true);
        editor.ApplyFont(10, 96, false);
        editor.ApplyTheme(tasknotes::model::SystemTheme::Dark, RGB(38, 38, 42), RGB(246, 246, 248));

        const std::wstring mdSample = L"# Main Title\nSome **bold** and `code` text";
        editor.SetText(mdSample);
        ExpectTrue(editor.GetText() == mdSample, "MarkdownEditor_LosslessPlainTextRoundTrip");

        if (editor.IsRichEdit()) {
            // Query default height vs H1 heading height + bold flag
            CHARFORMAT2W defCf{};
            defCf.cbSize = sizeof(CHARFORMAT2W);
            SendMessageW(editor.GetHwnd(), EM_GETCHARFORMAT, SCF_DEFAULT, reinterpret_cast<LPARAM>(&defCf));

            CHARRANGE h1Sel{2, 6}; // "Main" inside "# Main Title"
            SendMessageW(editor.GetHwnd(), EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&h1Sel));
            CHARFORMAT2W h1Cf{};
            h1Cf.cbSize = sizeof(CHARFORMAT2W);
            SendMessageW(editor.GetHwnd(), EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&h1Cf));
            ExpectTrue((h1Cf.dwEffects & CFE_BOLD) != 0 && h1Cf.yHeight > defCf.yHeight,
                       "MarkdownEditor_AppliesH1SizeAndBold");

            const size_t boldPos = mdSample.find(L"bold");
            CHARRANGE    boldSel{static_cast<LONG>(boldPos), static_cast<LONG>(boldPos + 4)};
            SendMessageW(editor.GetHwnd(), EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&boldSel));
            CHARFORMAT2W boldCf{};
            boldCf.cbSize = sizeof(CHARFORMAT2W);
            SendMessageW(editor.GetHwnd(), EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&boldCf));
            ExpectTrue((boldCf.dwEffects & CFE_BOLD) != 0,
                       "MarkdownEditor_AppliesBoldAtExactMultiLineOffset");

            const size_t codePos = mdSample.find(L"code");
            CHARRANGE    codeSel{static_cast<LONG>(codePos), static_cast<LONG>(codePos + 4)};
            SendMessageW(editor.GetHwnd(), EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&codeSel));
            CHARFORMAT2W codeCf{};
            codeCf.cbSize = sizeof(CHARFORMAT2W);
            SendMessageW(editor.GetHwnd(), EM_GETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&codeCf));
            ExpectTrue(std::wstring(codeCf.szFaceName) == L"Consolas",
                       "MarkdownEditor_AppliesMonospaceToInlineCode");

            // Toggle back to plain text preserves text cleanly
            editor.SetMarkdownEnabled(false);
            ExpectTrue(!editor.IsMarkdownEnabled() && editor.GetText() == mdSample,
                       "MarkdownEditor_DisableMarkdownPreservesText");
        }

        editor.Shutdown();
        DestroyWindow(hiddenHost);
    }

    return gMarkdownFailures;
}
