#include "mail/MailPromptContent.h"
#include <iostream>
#include <string>

int main()
{
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << "\n";
        if (!ok) ++failures;
    };

    const std::wstring body =
        L"お世話になっております。\nご依頼の件、確認します。\n\n-- \n"
        L"株式会社Example\n営業部\nTEL: 03-1234-5678\ninfo@example.jp";
    const std::wstring context = MailPromptContent::BuildEmailContext(L"見積の件", body);
    check(context.find(L"【差出人】") == std::wstring::npos,
        "email context has no sender field");
    check(context.find(L"info@example.jp") == std::wstring::npos,
        "obvious signature contact is excluded");
    check(context.find(L"ご依頼の件、確認します。") != std::wstring::npos,
        "message body is retained");
    check(context.find(L"見積の件") != std::wstring::npos,
        "subject is retained");
    const std::wstring roles =
        MailPromptContent::BuildConsultationRoleContext(L"本田 信一 <honda@example.jp>");
    check(roles.find(L"本田 信一 <honda@example.jp>") != std::wstring::npos,
        "selected mail From is explicitly included as the reply recipient");
    check(roles.find(L"返信案の宛先") != std::wstring::npos,
        "selected mail sender is not treated as the reply author");
    check(roles.find(L"引用された過去メール") != std::wstring::npos,
        "quoted historical messages cannot override the selected mail direction");
    check(roles.find(L"架空の氏名・会社名を作らず") != std::wstring::npos,
        "unknown reply author identity is not fabricated");
    check(roles.find(L"返信文案の作成依頼ではなく、内容についての相談") != std::wstring::npos,
        "asking whether a reply idea is appropriate is treated as consultation");
    check(roles.find(L"完成した返信メールを作成してはいけません") != std::wstring::npos,
        "consultation does not automatically generate a complete reply email");
    check(roles.find(L"内容の是非や技術的・実務的な妥当性を評価") != std::wstring::npos,
        "consultation evaluates the proposed content before suggesting wording");
    const std::wstring unknownRoles = MailPromptContent::BuildConsultationRoleContext(L"");
    check(unknownRoles.find(L"返信先の氏名・組織を推測してはいけません") != std::wstring::npos,
        "missing sender metadata requires neutral handling");


    const std::wstring ordinary =
        L"説明の前半です。\n------\n説明の後半です。";
    check(MailPromptContent::BuildEmailContext(L"説明", ordinary).find(ordinary) != std::wstring::npos,
        "ordinary divider and following prose are retained");

    // A flattened HTML/plain alternative can place the actual message and
    // signature markers on one line. Signature heuristics must never erase it.
    const std::wstring flattened =
        L"口座情報の更新が必要です。当社では本人確認を実施します。"
        L"株式会社Example TEL: 03-1234-5678 info@example.jp";
    const std::wstring flattenedContext =
        MailPromptContent::BuildEmailContext(L"重要なお知らせ", flattened);
    check(flattenedContext.find(L"口座情報の更新が必要です。") != std::wstring::npos,
        "flattened body is preserved when signature stripping would empty it");
    check(flattenedContext.find(L"本人確認を実施します。") != std::wstring::npos,
        "flattened body content is not discarded");

    return failures == 0 ? 0 : 1;
}
