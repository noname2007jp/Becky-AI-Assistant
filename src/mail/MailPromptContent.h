#pragma once

#include "MailSignatureStripper.h"
#include <string>

namespace MailPromptContent
{
inline std::wstring BuildConsultationRoleContext(const std::wstring& selectedMailFrom)
{
    std::wstring context =
        L"【相談回答の方針（返信文案作成とは別機能）】\\n"
        L"これはメール相談です。質問が内容の妥当性、賛否、考え方について意見や評価を求めている場合は、質問そのものへの結論・理由・注意点・改善案を回答してください。\\n"
        L"ユーザーが返信文案の作成や書き換えを明示的に依頼しない限り、完成した返信メールを作成してはいけません。\\n"
        L"「この内容を盛り込んで返信しようと思うがいいか」「この返し方でよいか」などは、返信文案の作成依頼ではなく、内容についての相談です。\\n"
        L"相談への回答では、宛名・挨拶・署名を含む完成メールを出さず、まず内容の是非や技術的・実務的な妥当性を評価してください。必要な場合に限り、短い表現例や修正案を補足してください。\\n\\n"
        L"【メール相談・返信案における送受信者の役割（最優先）】\n"
        L"現在Becky!で選択されているメールが、今回相談対象の最新メールです。引用された過去メールではなく、この最新メールを基準に送受信者を判断してください。\n";
    if (!selectedMailFrom.empty())
    {
        context += L"選択中メールのFrom（送信者・今回の返信先）: " + selectedMailFrom + L"\n";
        context += L"このFromの人物・組織は返信案の宛先です。返信案の差出人として名乗ったり、その人物の立場で回答したりしてはいけません。\n";
    }
    else
    {
        context += L"選択中メールのFrom情報を取得できていません。返信先の氏名・組織を推測してはいけません。\n";
    }
    context +=
        L"返信案は、現在Becky!を操作しているユーザー（選択中メールを受信した側）の立場で、選択中メールのFromへ返す文章です。送信者と受信者を逆転させてはいけません。\n"
        L"本文中のTo欄、署名、引用された過去メールのFrom/Toや「○○ wrote:」等は、過去のやり取りを示す参考情報です。最新メールのFromと混同せず、引用内の人物になり代わって返信してはいけません。\n"
        L"返信案の冒頭の宛名は選択中メールのFrom側、本文・署名は現在のBecky!ユーザー側にしてください。現在のユーザーの氏名・会社名を確実に特定できない場合は、架空の氏名・会社名を作らず、署名を省略してください。\n"
        L"AI相談の回答内で返信文案を例示する場合も、この送受信者の向きを必ず守ってください。\n\n";
    return context;
}

inline std::wstring BuildEmailContext(
    const std::wstring& subject,
    const std::wstring& body,
    const std::wstring& subjectLabel = L"【件名】",
    const std::wstring& bodyLabel = L"【メール本文】")
{
    // Signature detection is heuristic. If it classifies the entire body
    // as a signature (possible when HTML text is flattened into one line),
    // preserve the original body rather than sending an empty message to Gemini.
    const std::wstring strippedBody = MailSignature::RemoveObviousSignature(body);
    const std::wstring& effectiveBody = strippedBody.empty() ? body : strippedBody;

    return subjectLabel + L"\n" + subject + L"\n\n" +
        bodyLabel + L"\n" + effectiveBody;
}
}
