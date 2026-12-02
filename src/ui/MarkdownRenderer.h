#pragma once

#include <cstddef>
#include <string>
#include <algorithm>
#include <cwctype>
#include <vector>

namespace MarkdownRenderer
{
    struct Range { size_t start = 0; size_t length = 0; };
    struct Result
    {
        std::wstring text;
        std::vector<Range> bold;
        std::vector<Range> headings;
        std::vector<Range> code;
    };

    inline bool IsHorizontalRule(const std::wstring& line, size_t first)
    {
        size_t count = 0;
        wchar_t marker = 0;
        for (size_t i = first; i < line.size(); ++i)
        {
            const wchar_t ch = line[i];
            if (ch == L' ' || ch == L'\t') continue;
            if (ch != L'-' && ch != L'*' && ch != L'_') return false;
            if (!marker) marker = ch;
            if (marker != ch) return false;
            ++count;
        }
        return count >= 3;
    }

    // Find a matching ** or __ marker outside inline-code spans.
    // A marker inside `...` must not accidentally close an outer bold span.
    inline size_t FindClosingBoldMarker(const std::wstring& line, size_t begin,
        size_t end, wchar_t marker)
    {
        bool inCode = false;
        for (size_t i = begin; i + 1 < end; ++i)
        {
            if (line[i] == static_cast<wchar_t>(96))
            {
                inCode = !inCode;
                continue;
            }
            if (!inCode && line[i] == marker && line[i + 1] == marker)
                return i;
        }
        return std::wstring::npos;
    }

    inline std::wstring NormalizeMarkdownEscapes(const std::wstring& source)
    {
        std::wstring normalized;
        normalized.reserve(source.size());
        for (size_t i = 0; i < source.size(); ++i)
        {
            if (source[i] == L'\\' && i + 3 < source.size() &&
                source[i + 1] == L'r' && source[i + 2] == L'\\' &&
                source[i + 3] == L'n')
            {
                normalized += L"\r\n";
                i += 3;
                continue;
            }
            if (source[i] == L'\\' && i + 1 < source.size() &&
                source[i + 1] == L'n')
            {
                normalized += L"\n";
                ++i;
                continue;
            }
            if (source[i] == L'\\' && i + 1 < source.size())
            {
                const wchar_t next = source[i + 1];
                if (next == L'|' || next == L'<' || next == L'>' ||
                    next == L'*' || next == L'_' || next == L'#' ||
                    next == L'-' || next == L'.' ||
                    next == L'+' || next == L'(' || next == L')' ||
                    next == L'[' || next == L']' || next == L'{' ||
                    next == L'}' || next == L'!')
                    continue;
            }
            if (source[i] == L'\\' &&
                (i + 1 == source.size() || source[i + 1] == L'\r' || source[i + 1] == L'\n'))
                continue;
            normalized += source[i];
        }
        return normalized;
    }

    inline std::wstring CleanHtmlBreaks(std::wstring value);

    inline void AppendInline(const std::wstring& line, size_t begin, size_t end,
        Result& result, bool codeLine = false)
    {
        if (codeLine)
        {
            const std::wstring clean = CleanHtmlBreaks(line.substr(begin, end - begin));
            const size_t start = result.text.size();
            result.text += clean;
            if (result.text.size() > start) result.code.push_back({ start, result.text.size() - start });
            return;
        }
        bool bold = false, code = false;
        wchar_t boldMarker = 0;
        size_t boldStart = 0, codeStart = 0;

        // Determine where the paragraph's actual content begins. The marker
        // may follow a bullet prefix that was already present in provider text
        // (for example, "・ **text") rather than a Markdown list prefix.
        size_t firstContent = begin;
        while (firstContent < end &&
            (line[firstContent] == L' ' || line[firstContent] == L'\t'))
            ++firstContent;
        if (firstContent + 1 < end &&
            line[firstContent] == L'・' && line[firstContent + 1] == L' ')
            firstContent += 2;

        for (size_t i = begin; i < end;)
        {
            if (!code && i + 1 < end &&
                ((line[i] == L'*' && line[i + 1] == L'*') ||
                 (line[i] == L'_' && line[i + 1] == L'_')))
            {
                const wchar_t marker = line[i];
                const size_t close = FindClosingBoldMarker(line, i + 2, end, marker);
                if (!bold && close == std::wstring::npos && i == firstContent)
                {
                    // Providers occasionally emit an opening bold marker without
                    // its closing pair at the start of a bullet/paragraph. Do not
                    // leak the Markdown delimiter into the plain EDIT control.
                    i += 2;
                    continue;
                }
                if ((!bold && close != std::wstring::npos) || (bold && marker == boldMarker))
                {
                    if (!bold) { bold = true; boldMarker = marker; boldStart = result.text.size(); }
                    else
                    {
                        if (result.text.size() > boldStart)
                            result.bold.push_back({ boldStart, result.text.size() - boldStart });
                        bold = false;
                        boldMarker = 0;
                    }
                    i += 2;
                    continue;
                }
            }
            if (line[i] == static_cast<wchar_t>(96))
            {
                const size_t close = line.find(static_cast<wchar_t>(96), i + 1);
                if ((!code && close != std::wstring::npos && close < end) || code)
                {
                    if (!code) { code = true; codeStart = result.text.size(); }
                    else
                    {
                        if (result.text.size() > codeStart)
                            result.code.push_back({ codeStart, result.text.size() - codeStart });
                        code = false;
                    }
                    ++i;
                    continue;
                }
            }
            result.text += line[i++];
        }
        // Unmatched delimiters are left as literal text; they must not style
        // the remainder of the line accidentally.
    }

    inline std::wstring CleanHtmlBreaks(std::wstring value)
    {
        for (size_t p = 0; p < value.size();)
        {
            if (value[p] != L'<') { ++p; continue; }
            std::wstring tail = value.substr(p, (std::min)(size_t(6), value.size() - p));
            for (auto& ch : tail) ch = static_cast<wchar_t>(std::towlower(ch));
            const size_t n = tail.compare(0, 6, L"<br />") == 0 ? 6 :
                (tail.compare(0, 5, L"<br/>") == 0 ? 5 :
                (tail.compare(0, 4, L"<br>") == 0 ? 4 : 0));
            if (!n) { ++p; continue; }

            // Collapse whitespace around the replacement so table cells such
            // as "address  <br>contact" become "address / contact".
            size_t start = p;
            while (start > 0 && (value[start - 1] == L' ' || value[start - 1] == L'\t'))
                --start;
            size_t end = p + n;
            while (end < value.size() && (value[end] == L' ' || value[end] == L'\t'))
                ++end;
            value.replace(start, end - start, L" / ");
            p = start + 3;
        }
        return value;
    }

    // In ordinary prose, HTML <br> tags are real line breaks. Keep the
    // slash-style replacement only for Markdown table cells, where it separates
    // values within a single rendered item.
    inline std::wstring CleanHtmlBreaksAsLineBreaks(std::wstring value)
    {
        for (size_t p = 0; p < value.size();)
        {
            if (value[p] != L'<') { ++p; continue; }
            std::wstring tail = value.substr(p, (std::min)(size_t(6), value.size() - p));
            for (auto& ch : tail) ch = static_cast<wchar_t>(std::towlower(ch));
            const size_t n = tail.compare(0, 6, L"<br />") == 0 ? 6 :
                (tail.compare(0, 5, L"<br/>") == 0 ? 5 :
                (tail.compare(0, 4, L"<br>") == 0 ? 4 : 0));
            if (!n) { ++p; continue; }

            size_t start = p;
            while (start > 0 && (value[start - 1] == L' ' || value[start - 1] == L'\t'))
                --start;
            size_t end = p + n;
            while (end < value.size() && (value[end] == L' ' || value[end] == L'\t'))
                ++end;
            value.replace(start, end - start, L"\r\n");
            p = start + 2;
        }
        return value;
    }

    // Consultation answers sometimes use a compact pseudo-table format instead of
    // Markdown table syntax. Split the known field separator into a readable
    // second line, without treating ordinary URL/path slashes as delimiters.
    inline std::wstring FormatConsultationItemLine(std::wstring line)
    {
        const size_t item = line.find(L"項目：");
        const size_t separator = line.find(L" / 内容・懸念点：");
        if (item == std::wstring::npos || separator == std::wstring::npos ||
            separator < item)
            return line;

        line.replace(separator, std::wstring(L" / 内容・懸念点：").size(),
            L"\r\n　内容・懸念点：");

        // Remove the trailing pseudo-table separator ("/") and its padding.
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
            line.pop_back();
        // Strip only a whitespace-delimited pseudo-table marker. A URL/path
        // whose final character is '/' must remain intact.
        if (line.size() >= 2 && line.back() == L'/' &&
            (line[line.size() - 2] == L' ' || line[line.size() - 2] == L'\t'))
        {
            line.pop_back();
            while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
                line.pop_back();
        }
        return line;
    }

    // Consultation providers sometimes return Markdown-like content compressed
    // into one line with " / " separators. Restore paragraph/list structure
    // across the whole answer, while protecting inline code, bold text, URLs,
    // and common filesystem-root expressions such as " /home" and " / には".
    inline std::wstring FormatConsultationStepLine(std::wstring line)
    {
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
            line.pop_back();
        // A trailing slash is a pseudo-separator only when it is preceded
        // by whitespace. Preserve a URL or filesystem path ending in '/'.
        if (line.size() >= 2 && line.back() == L'/' &&
            (line[line.size() - 2] == L' ' || line[line.size() - 2] == L'\t'))
        {
            line.pop_back();
            while (!line.empty() && (line.back() == L' ' || line.back() == L'\t'))
                line.pop_back();
        }

        auto beginsWithPathParticle = [&](size_t at) {
            const wchar_t* particles[] = {
                L"には", L"のみ", L"とは", L"に", L"と", L"の", L"は", L"が",
                L"を", L"へ", L"で", L"から", L"まで"
            };
            for (const wchar_t* particle : particles) {
                const size_t n = std::wstring(particle).size();
                if (at + n <= line.size() && line.compare(at, n, particle) == 0)
                    return true;
            }
            return false;
        };

        std::wstring formatted;
        formatted.reserve(line.size() + 32);
        bool inBold = false;
        bool inCode = false;
        for (size_t i = 0; i < line.size();)
        {
            if (line[i] == L'`' && !inBold)
            {
                inCode = !inCode;
                formatted += line[i++];
                continue;
            }
            if (!inCode && i + 1 < line.size() && line[i] == L'*' && line[i + 1] == L'*')
            {
                inBold = !inBold;
                formatted += L"**";
                i += 2;
                continue;
            }
            if (!inCode && !inBold && i + 2 < line.size() &&
                line.compare(i, 3, L" / ") == 0)
            {
                const size_t next = i + 3;
                if (!beginsWithPathParticle(next))
                    formatted += L"\r\n　";
                else
                    formatted += L" / ";
                i += 3;
                continue;
            }
            formatted += line[i++];
        }

        // A numbered list can follow an option label without a slash, e.g.
        // "**Separate /home**：1. **Data protection**". Put each first item
        // on a new line rather than leaving the heading and list fused.
        std::wstring listed;
        listed.reserve(formatted.size() + 16);
        for (size_t i = 0; i < formatted.size();)
        {
            if (formatted[i] == L'：' && i + 2 < formatted.size() &&
                formatted[i + 1] >= L'0' && formatted[i + 1] <= L'9')
            {
                size_t end = i + 1;
                while (end < formatted.size() && formatted[end] >= L'0' && formatted[end] <= L'9') ++end;
                if (end + 1 < formatted.size() && formatted[end] == L'.' && formatted[end + 1] == L' ')
                {
                    listed += L"：\r\n　";
                    i++;
                    continue;
                }
            }
            listed += formatted[i++];
        }
        return listed;
    }

    inline bool IsTableLine(const std::wstring& line)
    {
        return line.size() >= 2 && line.find(L'|') != std::wstring::npos &&
            line.find(L'|', line.find(L'|') + 1) != std::wstring::npos;
    }

    inline bool IsTableSeparator(const std::wstring& line)
    {
        if (!IsTableLine(line)) return false;
        for (wchar_t c : line) if (c != L'|' && c != L'-' && c != L':' && c != L' ') return false;
        return line.find(L'-') != std::wstring::npos;
    }

    inline std::vector<std::wstring> TableCells(const std::wstring& line)
    {
        std::vector<std::wstring> cells;
        size_t p = line.find(L'|') + 1;
        while (p <= line.size()) {
            size_t e = line.find(L'|', p); if (e == std::wstring::npos) e = line.size();
            // Keep HTML <br> markers until AppendTable can turn them into
            // actual CRLF breaks inside the corresponding cell.
            std::wstring cell = line.substr(p, e - p);
            while (!cell.empty() && (cell.front() == L' ' || cell.front() == L'\t')) cell.erase(cell.begin());
            while (!cell.empty() && (cell.back() == L' ' || cell.back() == L'\t')) cell.pop_back();
            cells.push_back(cell); if (e == line.size()) break; p = e + 1;
        }
        return cells;
    }

    inline void AppendTable(const std::vector<std::wstring>& lines, size_t first, size_t last, Result& result)
    {
        std::vector<std::wstring> headers;
        for (size_t i = first; i <= last; ++i)
        {
            if (IsTableSeparator(lines[i])) continue;
            auto cells = TableCells(lines[i]);
            if (headers.empty())
            {
                headers = std::move(cells);
                continue;
            }

            bool firstValue = true;
            for (size_t c = 0; c < cells.size(); ++c)
            {
                if (cells[c].empty()) continue;
                result.text += firstValue ? L"・" : L"　";
                if (c < headers.size() && !headers[c].empty())
                {
                    AppendInline(headers[c], 0, headers[c].size(), result);
                    result.text += L"：";
                }
                const std::wstring cell = CleanHtmlBreaksAsLineBreaks(cells[c]);
                AppendInline(cell, 0, cell.size(), result);
                result.text += L"\\r\\n";
                firstValue = false;
            }
        }
        if (result.text.size() >= 2 &&
            result.text.compare(result.text.size() - 2, 2, L"\\r\\n") == 0)
            result.text.resize(result.text.size() - 2);
    }

    struct RepeatedComparisonRow
    {
        std::wstring leftLabel;
        std::wstring rightLabel;
        std::wstring leftValue;
        std::wstring rightValue;
    };

    inline bool ParseRepeatedComparisonRow(const std::wstring& sourceLine,
        RepeatedComparisonRow& row)
    {
        std::wstring line = sourceLine;
        while (!line.empty() && (line.back() == L' ' || line.back() == L'\t')) line.pop_back();
        if (!line.empty() && line.back() == L'/') {
            line.pop_back();
            while (!line.empty() && (line.back() == L' ' || line.back() == L'\t')) line.pop_back();
        }
        if (!line.empty() && line.front() == L'・') line.erase(line.begin());

        const size_t leftColon = line.find(L'：');
        if (leftColon == std::wstring::npos) return false;
        const size_t pairSeparator = line.find(L" / ", leftColon + 1);
        if (pairSeparator == std::wstring::npos) return false;
        const size_t rightStart = pairSeparator + 3;
        const size_t rightColon = line.find(L'：', rightStart);
        if (rightColon == std::wstring::npos) return false;

        row.leftLabel = line.substr(0, leftColon);
        row.leftValue = line.substr(leftColon + 1, pairSeparator - leftColon - 1);
        row.rightLabel = line.substr(rightStart, rightColon - rightStart);
        row.rightValue = line.substr(rightColon + 1);
        auto trim = [](std::wstring& value) {
            while (!value.empty() && (value.front() == L' ' || value.front() == L'\t')) value.erase(value.begin());
            while (!value.empty() && (value.back() == L' ' || value.back() == L'\t')) value.pop_back();
        };
        trim(row.leftValue);
        trim(row.rightValue);
        // Only treat explicit parenthesized option names as comparison columns.
        // Generic labels such as "項目" / "内容・懸念点" belong to ordinary
        // consultation items and must keep the existing item formatter.
        const bool leftOption = row.leftLabel.find(L'（') != std::wstring::npos &&
            row.leftLabel.find(L'）') != std::wstring::npos;
        const bool rightOption = row.rightLabel.find(L'（') != std::wstring::npos &&
            row.rightLabel.find(L'）') != std::wstring::npos;
        return !row.leftLabel.empty() && !row.rightLabel.empty() &&
            row.leftLabel != row.rightLabel && leftOption && rightOption;
    }

    inline std::wstring NormalizeRepeatedComparisonRows(const std::wstring& source)
    {
        std::vector<std::wstring> lines;
        size_t pos = 0;
        while (pos < source.size()) {
            size_t end = source.find(L'\n', pos);
            if (end == std::wstring::npos) end = source.size();
            size_t lineEnd = end;
            if (lineEnd > pos && source[lineEnd - 1] == L'\r') --lineEnd;
            lines.push_back(source.substr(pos, lineEnd - pos));
            pos = end + (end < source.size() ? 1 : 0);
        }

        std::wstring output;
        for (size_t i = 0; i < lines.size();) {
            RepeatedComparisonRow first;
            if (!ParseRepeatedComparisonRow(lines[i], first)) {
                output += lines[i++];
                if (i < lines.size()) output += L"\n";
                continue;
            }

            std::vector<RepeatedComparisonRow> rows{ first };
            size_t next = i + 1;
            while (next < lines.size()) {
                RepeatedComparisonRow candidate;
                if (!ParseRepeatedComparisonRow(lines[next], candidate) ||
                    candidate.leftLabel != first.leftLabel ||
                    candidate.rightLabel != first.rightLabel)
                    break;
                rows.push_back(std::move(candidate));
                ++next;
            }
            if (rows.size() < 2) {
                output += lines[i++];
                if (i < lines.size()) output += L"\n";
                continue;
            }

            auto appendColumn = [&](const std::wstring& label, bool left) {
                output += L"## " + label + L"\n";
                std::wstring activeSection;
                for (const auto& row : rows) {
                    std::wstring value = left ? row.leftValue : row.rightValue;
                    while (!value.empty() && (value.front() == L' ' || value.front() == L'\t')) value.erase(value.begin());
                    const bool section = value.size() >= 4 && value.front() == L'*' &&
                        value[1] == L'*' && value.find(L"**", 2) != std::wstring::npos;
                    if (section) {
                        const size_t close = value.find(L"**", 2);
                        activeSection = value.substr(2, close - 2);
                        output += L"### " + activeSection + L"\n";
                        value.erase(0, close + 2);
                        while (!value.empty() && value.front() == L' ') value.erase(value.begin());
                    }
                    if (value.empty()) continue;
                    if (value.rfind(L"・", 0) == 0) value.erase(0, 1);
                    else if (value.rfind(L"- ", 0) == 0 || value.rfind(L"* ", 0) == 0) value.erase(0, 2);
                    output += L"・" + value + L"\n";
                }
            };
            appendColumn(first.leftLabel, true);
            output += L"\n";
            appendColumn(first.rightLabel, false);
            i = next;
            if (i < lines.size()) output += L"\n";
        }
        return output;
    }

    // Providers occasionally concatenate a Markdown heading to the end of a
    // paragraph (for example, "...分散## 続き"). Restore the heading boundary
    // before the normal line-oriented renderer processes the response.
    inline std::wstring NormalizeEmbeddedHeadings(const std::wstring& source)
    {
        std::wstring output;
        output.reserve(source.size() + 32);
        bool inCode = false;
        for (size_t i = 0; i < source.size();)
        {
            if (source[i] == L'`')
            {
                inCode = !inCode;
                output += source[i++];
                continue;
            }
            if (!inCode && source[i] == L'#' && i + 1 < source.size() && source[i + 1] == L'#')
            {
                size_t markerEnd = i + 2;
                while (markerEnd < source.size() && source[markerEnd] == L'#' && markerEnd - i < 6) ++markerEnd;
                if (markerEnd < source.size() && source[markerEnd] == L' ' &&
                    !output.empty() && output.back() != L'\n' && output.back() != L'\r')
                    output += L"\r\n";
                output.append(source, i, markerEnd - i);
                i = markerEnd;
                continue;
            }
            output += source[i++];
        }
        return output;
    }

    inline Result Render(const std::wstring& source)
    {
        Result result;
        const std::wstring normalizedSource = NormalizeEmbeddedHeadings(
            NormalizeMarkdownEscapes(NormalizeRepeatedComparisonRows(source)));
        const std::wstring& input = normalizedSource;
        size_t pos = 0;
        bool fencedCode = false;
        while (pos < input.size())
        {
            size_t end = input.find(L'\n', pos);
            if (end == std::wstring::npos) end = input.size();
            size_t lineEnd = end;
            if (lineEnd > pos && input[lineEnd - 1] == L'\r') --lineEnd;
            const std::wstring line = input.substr(pos, lineEnd - pos);
            size_t first = 0;
            while (first < line.size() && (line[first] == L' ' || line[first] == L'\t')) ++first;
            const bool fence = first + 2 < line.size() && line.compare(first, 3, L"```") == 0;
            if (!fencedCode && !fence && IsTableLine(line)) {
                size_t tableEnd = pos;
                size_t scan = pos + 1;
                while (scan < input.size()) {
                    size_t next = input.find(L'\n', scan); if (next == std::wstring::npos) next = input.size();
                    size_t nend = next; if (nend > scan && input[nend-1] == L'\r') --nend;
                    if (!IsTableLine(input.substr(scan, nend-scan))) break;
                    tableEnd = scan; scan = next + (next < input.size() ? 1 : 0);
                }
                std::vector<std::wstring> tableLines;
                size_t scanLine = pos;
                while (scanLine <= tableEnd) { size_t n = input.find(L'\n', scanLine); if (n == std::wstring::npos) n=input.size(); size_t ne=n; if(ne>scanLine&&input[ne-1]==L'\r')--ne; tableLines.push_back(input.substr(scanLine,ne-scanLine)); scanLine=n+(n<input.size()?1:0); }
                AppendTable(tableLines, 0, tableLines.size()-1, result);
                size_t nextPos = input.find(L'\n', tableEnd); pos = nextPos == std::wstring::npos ? input.size() : nextPos + 1;
                continue;
            }
            if (fence) fencedCode = !fencedCode;
            else if (fencedCode) AppendInline(line, 0, line.size(), result, true);
            else if (IsHorizontalRule(line, first))
            {
                const size_t start = result.text.size();
                result.text += L"────────────────────────";
                result.bold.push_back({ start, result.text.size() - start });
            }
            else
            {
                const std::wstring cleanLine = FormatConsultationStepLine(
                    FormatConsultationItemLine(CleanHtmlBreaksAsLineBreaks(line)));
                size_t contentStart = first;
                size_t hashes = 0;
                while (contentStart + hashes < cleanLine.size() && cleanLine[contentStart + hashes] == L'#' && hashes < 6) ++hashes;
                bool heading = hashes > 0 && contentStart + hashes < cleanLine.size() && cleanLine[contentStart + hashes] == L' ';
                if (heading) contentStart += hashes + 1;

                const size_t lineStart = result.text.size();
                result.text.append(cleanLine, 0, heading ? first : contentStart);
                if (!heading && contentStart == first && first + 1 < cleanLine.size() &&
                    (cleanLine[first] == L'*' || cleanLine[first] == L'-' || cleanLine[first] == L'+') &&
                    cleanLine[first + 1] == L' ')
                {
                    result.text.replace(lineStart + first, 2, L"・ ");
                    contentStart = first + 2;
                }
                else if (!heading && contentStart == first)
                {
                    size_t digits = first;
                    while (digits < cleanLine.size() && cleanLine[digits] >= L'0' && cleanLine[digits] <= L'9') ++digits;
                    if (digits > first && digits + 1 < cleanLine.size() &&
                        (cleanLine[digits] == L'.' || cleanLine[digits] == L')') && cleanLine[digits + 1] == L' ')
                    {
                        contentStart = digits + 2;
                        result.text.append(cleanLine, first, contentStart - first);
                    }
                }
                const size_t formattedStart = result.text.size();
                AppendInline(cleanLine, contentStart, cleanLine.size(), result);
                const size_t formattedLength = result.text.size() - formattedStart;
                if (heading && formattedLength > 0)
                    result.headings.push_back({ formattedStart, formattedLength });
            }
            // Standard multiline EDIT controls require CRLF paragraph breaks.
            // Keep the rendered text in the native format expected by EDITTEXT.
            if (end < input.size()) result.text += L"\r\n";
            pos = end + (end < input.size() ? 1 : 0);
        }
        return result;
    }
}
