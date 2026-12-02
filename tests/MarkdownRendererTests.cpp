#include "ui/MarkdownRenderer.h"
#include <iostream>
#include <string>

int main()
{
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << "\n";
        if (!ok) ++failures;
    };
    const std::wstring markdown =
        L"### 主な不審点・根拠\r\n"
        L"* **不審なURL:** 公式URLとは異なります。\r\n"
        L"* **宛名:** `ogata 様` となっています。\r\n"
        L"---\r\n"
        L"1. URLをクリックしない\r\n"
        L"2. 個人情報を入力しない\r\n";
    const auto rendered = MarkdownRenderer::Render(markdown);
    check(rendered.text.find(L"###") == std::wstring::npos, "heading markers are removed");
    check(rendered.text.find(L"**") == std::wstring::npos, "bold markers are removed");
    check(rendered.text.find(L"* ") == std::wstring::npos, "unordered list markers are converted");
    check(rendered.text.find(L"---") == std::wstring::npos, "horizontal rule is converted");
    check(rendered.text.find(L"・ 不審なURL:") != std::wstring::npos, "unordered list uses Japanese bullet");
    check(rendered.text.find(L"1. URLをクリックしない") != std::wstring::npos, "ordered list numbering is retained");
    check(rendered.text.find(L"ogata 様") != std::wstring::npos, "inline code content is retained");
    check(!rendered.bold.empty(), "bold ranges are produced");
    check(!rendered.headings.empty(), "heading ranges are produced");
    check(!rendered.code.empty(), "inline code ranges are produced");
    const auto ordinary = MarkdownRenderer::Render(L"説明の前半です。\r\n------\r\n説明の後半です。");
    check(ordinary.text.find(L"説明の後半です。") != std::wstring::npos, "text around horizontal rules is retained");
    const auto plain = MarkdownRenderer::Render(L"通常の文章です。\r\n次の行です。");
    check(plain.text.find(L"通常の文章です。") != std::wstring::npos &&
        plain.text.find(L"次の行です。") != std::wstring::npos, "plain text and line breaks are retained");

    const auto codeMarker = MarkdownRenderer::Render(L"**重要な説明 `**` の続き**");
    check(codeMarker.text == L"重要な説明 ** の続き", "bold markers inside inline code are preserved");
    check(codeMarker.bold.size() == 1, "bold span closes after inline code");
    check(codeMarker.code.size() == 1, "inline code span is formatted independently");

    const auto unmatchedBold = MarkdownRenderer::Render(L"通常の文 **閉じていない太字");
    check(unmatchedBold.text == L"通常の文 **閉じていない太字", "unmatched bold marker remains literal");
    check(unmatchedBold.bold.empty(), "unmatched bold marker does not format trailing text");

    const auto unmatchedLeadingBold = MarkdownRenderer::Render(
        L"・ **確認できない、または認証に問題がある場合はメールを破棄するか、社内のセキュリティ担当に報告してください。");
    check(unmatchedLeadingBold.text ==
        L"・ 確認できない、または認証に問題がある場合はメールを破棄するか、社内のセキュリティ担当に報告してください。",
        "unmatched leading bold marker is removed from provider output");
    check(unmatchedLeadingBold.bold.empty(),
        "unmatched leading bold marker does not create an invalid formatting range");

    const auto unmatchedCode = MarkdownRenderer::Render(L"通常の文 `閉じていないコード");
    check(unmatchedCode.text == L"通常の文 `閉じていないコード", "unmatched code marker remains literal");
    check(unmatchedCode.code.empty(), "unmatched code marker does not format trailing text");

    const auto afterLines = MarkdownRenderer::Render(
        L"1行目\r\n2行目 **重要な単語** の後\r\n3行目 **最後**");
    auto hasOnlyCrLf = [](const std::wstring& value) {
        for (size_t i = 0; i < value.size(); ++i) {
            if (value[i] == L'\n' && (i == 0 || value[i - 1] != L'\r')) return false;
            if (value[i] == L'\r' && (i + 1 >= value.size() || value[i + 1] != L'\n')) return false;
        }
        return true;
    };
    check(afterLines.text.find(L"\r\n") != std::wstring::npos,
        "standard EDIT output uses CRLF paragraph breaks");
    check(hasOnlyCrLf(afterLines.text), "rendered paragraphs contain no lone CR or LF");
    check(afterLines.bold.size() == 2, "bold ranges after paragraph breaks are retained");
    if (afterLines.bold.size() == 2) {
        check(afterLines.text.substr(afterLines.bold[0].start, afterLines.bold[0].length) == L"重要な単語",
            "first bold range after a paragraph break aligns with the complete word");
        check(afterLines.text.substr(afterLines.bold[1].start, afterLines.bold[1].length) == L"最後",
            "later bold range remains aligned after multiple paragraph breaks");
    }

    const auto lfOnly = MarkdownRenderer::Render(
        L"1行目\n2行目 **重要な単語**\n3行目 **最後**");
    check(lfOnly.text.find(L"\r\n") != std::wstring::npos,
        "LF-only input is normalized to standard EDIT CRLF paragraph breaks");
    check(hasOnlyCrLf(lfOnly.text),
        "LF-only input does not create lone or duplicate paragraph breaks");
    check(lfOnly.bold.size() == 2,
        "bold ranges remain aligned after LF-only paragraph breaks");
    if (lfOnly.bold.size() == 2) {
        check(lfOnly.text.substr(lfOnly.bold[0].start, lfOnly.bold[0].length) == L"重要な単語",
            "first LF-only bold range is aligned");
        check(lfOnly.text.substr(lfOnly.bold[1].start, lfOnly.bold[1].length) == L"最後",
            "second LF-only bold range is aligned");
    }


    const auto table = MarkdownRenderer::Render(
        L"考察ポイント\r\n"
        L"| 項目 | 内容 |\r\n"
        L"|------|------|\r\n"
        L"| 1. アドレスの相違 | From: a@example.cn  <br>本文: a@example.com |\r\n"
        L"| 2. リスク | 偽装の可能性 |");
    check(table.text.find(L"|") == std::wstring::npos,
        "Markdown table pipes are removed from consultation output");
    check(table.text.find(L"項目：1. アドレスの相違") != std::wstring::npos,
        "Markdown table headers are converted to readable labels");
    check(table.text.find(L"From: a@example.cn\\r\\n本文: a@example.com") != std::wstring::npos,
        "HTML br tags inside table cells become separate readable lines");
    check(table.text.find(L"項目：1. アドレスの相違\\r\\n　内容：") != std::wstring::npos,
        "each Markdown table cell is displayed on its own labeled line");
    check(table.text.find(L"目安単価：") == std::wstring::npos,
        "table headers are not fabricated when the source row has fewer cells");
    const auto escapedTable = MarkdownRenderer::Render(
        L"\\| 項目 | 内容 |\r\n"
        L"\\|------|------|\r\n"
        L"\\| 1. アドレス | From: a@example.cn  \\<br>本文: a@example.com |");
    check(escapedTable.text.find(L"|") == std::wstring::npos,
        "escaped table pipes are normalized");
    check(escapedTable.text.find(L"From: a@example.cn\\r\\n本文: a@example.com") != std::wstring::npos,
        "escaped HTML break with surrounding spaces becomes a line break inside table cells");

    const auto consultationItems = MarkdownRenderer::Render(
        L"・項目：**正当性の確認** / 内容・懸念点：送信元ドメイン（.cn）と本文記載のドメイン（.com）が一致していない。 / \r\n"
        L"・項目：**フィッシング・なりすまし** / 内容・懸念点：攻撃者が正規ドメインの一部だけを使用する。 /");
    check(consultationItems.text.find(L"**") == std::wstring::npos,
        "bold Markdown markers are removed from consultation item labels");
    check(consultationItems.text.find(L"・項目：正当性の確認\r\n　内容・懸念点：") != std::wstring::npos,
        "consultation item details are displayed on a separate indented line");
    check(consultationItems.text.find(L"・項目：フィッシング・なりすまし\r\n　内容・懸念点：") != std::wstring::npos,
        "multiple consultation items are split consistently");
    check(consultationItems.text.find(L"懸念点：送信元ドメイン（.cn）と本文記載のドメイン（.com）が一致していない。 /") == std::wstring::npos,
        "trailing pseudo-table slash is removed");

    const auto htmlBreak = MarkdownRenderer::Render(L"1行目<br>2行目<br/>3行目<br />4行目");
    check(htmlBreak.text.find(L"<br") == std::wstring::npos,
        "HTML br variants are removed from ordinary consultation text");
    check(htmlBreak.text.find(L"1行目\r\n2行目\r\n3行目\r\n4行目") != std::wstring::npos,
        "HTML br variants become readable line breaks");

    const auto consultationSteps = MarkdownRenderer::Render(
        L"・ステップ：1. **メールヘッダーを確認** / 具体的な確認項目：`From:` アドレスが **正しいドメインか**。 / "
        L"`Received:` で実際にメールが通過したサーバーを追跡。 / "
        L"具体例・注意点：例：`edward@loongetech.com` が送信元。 / ");
    check(consultationSteps.text.find(L" / ") == std::wstring::npos,
        "compact consultation step separators become line breaks");
    check(consultationSteps.text.find(L"\r\n　具体的な確認項目：") != std::wstring::npos &&
        consultationSteps.text.find(L"\r\n　具体例・注意点：") != std::wstring::npos,
        "consultation step fields are separated into readable lines");
    check(consultationSteps.text.find(L"https://") == std::wstring::npos,
        "step fixture does not accidentally synthesize URLs");
    check(consultationSteps.bold.size() == 2,
        "bold spans are preserved across compact consultation fields");
    if (consultationSteps.bold.size() == 2) {
        check(consultationSteps.text.substr(consultationSteps.bold[0].start,
            consultationSteps.bold[0].length) == L"メールヘッダーを確認",
            "first bold span aligns to the complete step title");
        check(consultationSteps.text.substr(consultationSteps.bold[1].start,
            consultationSteps.bold[1].length) == L"正しいドメインか",
            "second bold span aligns after field splitting");
    }
    const auto consultationChecklist = MarkdownRenderer::Render(
        L"・チェック項目：**スイッチの SFP 仕様** / 具体的に確認すべき内容：・スイッチがサポートする SFP の種類（SFP-GBIC, SFP-CX4, SFP-28 等） / "
        L"・ポートの速度（1 GbE、10 GbE、100 GbE など） / 備考：旧 GS716T は 1 GbE の SFP を想定しています。新しいスイッチが 1 GbE の SFP をサポートしているかを必ず確認してください。 /");
    check(consultationChecklist.text.find(L" / ") == std::wstring::npos,
        "compact consultation checklist separators become line breaks");
    check(consultationChecklist.text.find(L"・チェック項目：スイッチの SFP 仕様") != std::wstring::npos,
        "checklist title remains on its own first line");
    check(consultationChecklist.text.find(L"具体的に確認すべき内容：") != std::wstring::npos &&
        consultationChecklist.text.find(L"備考：旧 GS716T") != std::wstring::npos,
        "checklist detail and notes remain visible after splitting");
    check(consultationChecklist.text.find(L"\r\n　・ポートの速度") != std::wstring::npos,
        "nested bullet item is moved to its own indented line");
    check(consultationChecklist.bold.size() == 1 &&
        consultationChecklist.text.substr(consultationChecklist.bold[0].start,
            consultationChecklist.bold[0].length) == L"スイッチの SFP 仕様",
        "checklist bold title range remains aligned after splitting");

    const auto compactComparison = MarkdownRenderer::Render(
        L"・**メリット** / **/ と /home を分ける**：1. **データ保護** / OSが破損・フォーマットされても /home のユーザーデータは残る。 / "
        L"2. **OS再インストール時の安全性** / 再インストールで /root だけリセットしても /home はそのまま。 / "
        L"**/ のみ（全てを一つのパーティションにまとめる）**：1. **設定が簡単** / パーティション数が少ないので管理が楽。");
    check(compactComparison.text.find(L" / ") == std::wstring::npos,
        "compact comparison separators are converted to paragraph breaks");
    check(compactComparison.text.find(L"・メリット\r\n") != std::wstring::npos,
        "comparison section heading is separated from its content");
    check(compactComparison.text.find(L"**/ と /home") == std::wstring::npos &&
        compactComparison.text.find(L"/ と /home を分ける") != std::wstring::npos,
        "filesystem path slash inside bold option heading is preserved");
    check(compactComparison.text.find(L"/home のユーザーデータ") != std::wstring::npos &&
        compactComparison.text.find(L"/root だけ") != std::wstring::npos,
        "absolute filesystem paths are preserved");
    check(compactComparison.text.find(L"：\r\n　1. データ保護") != std::wstring::npos,
        "numbered comparison items start on their own lines after Markdown rendering");
    check(compactComparison.text.find(L" / には") != std::wstring::npos ||
        compactComparison.text.find(L" /home") != std::wstring::npos,
        "path-like slash expressions are not mistaken for separators");

    const auto repeatedComparison = MarkdownRenderer::Render(
        L"・分ける（/ と /home を別パーティション）：**メリット** / 分けない（全て / にまとめる）：**メリット** / \n"
        L"・分ける（/ と /home を別パーティション）：・/home のデータ量が増えても、ルートパーティションのサイズを心配しなくて済む。 / 分けない（全て / にまとめる）：・設定がシンプルで、管理が楽。 / \n"
        L"・分ける（/ と /home を別パーティション）：**デメリット** / 分けない（全て / にまとめる）：**デメリット** / \n"
        L"・分ける（/ と /home を別パーティション）：・設定やバックアップに手間が増える。 / 分けない（全て / にまとめる）：・root が満杯になると、システム全体が影響を受ける。 /");
    auto countOccurrences = [](const std::wstring& text, const std::wstring& value) {
        size_t count = 0, pos = 0;
        while ((pos = text.find(value, pos)) != std::wstring::npos) { ++count; pos += value.size(); }
        return count;
    };
    check(repeatedComparison.text.find(L"分ける（/ と /home を別パーティション）") != std::wstring::npos &&
        repeatedComparison.text.find(L"分けない（全て / にまとめる）") != std::wstring::npos,
        "repeated comparison labels become separate column headings");
    check(countOccurrences(repeatedComparison.text, L"分ける（/ と /home を別パーティション）") == 1 &&
        countOccurrences(repeatedComparison.text, L"分けない（全て / にまとめる）") == 1,
        "comparison column labels are not repeated on every row");
    check(repeatedComparison.text.find(L"メリット") != std::wstring::npos &&
        repeatedComparison.text.find(L"デメリット") != std::wstring::npos &&
        repeatedComparison.text.find(L"/home のデータ量が増えても") != std::wstring::npos,
        "comparison sections and details remain readable");

    const auto consultationUrls = MarkdownRenderer::Render(
        L"・ステップ：4. **公式サイトの確認** / 具体例：https://www.example.com/ と https://www.example.cn/ を比較。 / ");
    check(consultationUrls.text.find(L"https://www.example.com/") != std::wstring::npos &&
        consultationUrls.text.find(L"https://www.example.cn/") != std::wstring::npos,
        "URL slashes are preserved while splitting spaced field separators");

    const auto trailingUrl = MarkdownRenderer::Render(
        L"公式URL：https://www.example.com/");
    check(trailingUrl.text.find(L"https://www.example.com/") != std::wstring::npos,
        "a URL ending in slash is preserved");

    const auto itemTrailingUrl = MarkdownRenderer::Render(
        L"項目：公式URLの確認 / 内容・懸念点：https://www.example.com/ /");
    check(itemTrailingUrl.text.find(L"https://www.example.com/") != std::wstring::npos,
        "item formatter removes its trailing separator without truncating a URL slash");

    check(consultationSteps.code.size() == 3,
        "inline code spans are preserved after field splitting");
    if (consultationSteps.code.size() == 3) {
        check(consultationSteps.text.substr(consultationSteps.code[0].start,
            consultationSteps.code[0].length) == L"From:",
            "From header code range is exact");
        check(consultationSteps.text.substr(consultationSteps.code[1].start,
            consultationSteps.code[1].length) == L"Received:",
            "Received header code range is exact");
    }

    const auto embeddedHeading = MarkdownRenderer::Render(
        L"3. パフォーマンス分散## / と /home を分ける（続き）\r\n"
        L"・メリット（続き）\r\n"
        L"4. パフォーマンス分散\r\n");
    check(embeddedHeading.text.find(L"パフォーマンス分散\r\n") != std::wstring::npos &&
        embeddedHeading.text.find(L"##") == std::wstring::npos,
        "embedded Markdown heading is separated from preceding paragraph");
    check(embeddedHeading.text.find(L"/ と /home を分ける（続き）") != std::wstring::npos,
        "filesystem path text in repaired heading is preserved");

    const auto compactRecommendation = MarkdownRenderer::Render(
        L"・選択肢：**/（root）だけで構築** / 推奨度：**◎** / 理由：① 容量管理が簡単。 / ② 設定が簡潔。 / ③ リサイズ作業が不要。 /");
    check(compactRecommendation.text.find(L" / ") == std::wstring::npos,
        "compact recommendation fields are split into readable lines");
    check(compactRecommendation.text.find(L"推奨度：◎") != std::wstring::npos &&
        compactRecommendation.text.find(L"理由：① 容量管理が簡単。") != std::wstring::npos &&
        compactRecommendation.text.find(L"② 設定が簡潔。") != std::wstring::npos &&
        compactRecommendation.text.find(L"③ リサイズ作業が不要。") != std::wstring::npos,
        "recommendation labels and numbered reasons remain intact");

    return failures == 0 ? 0 : 1;
}
