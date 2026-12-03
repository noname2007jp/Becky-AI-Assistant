#include "gemini/GeminiReplyPromptContent.h"

#include <iostream>
#include <string>

int main()
{
    int failures = 0;
    auto check = [&](bool ok, const char* name) {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << name << "\n";
        if (!ok) ++failures;
    };

    const std::wstring requirements = L"・納期は12月10日\n・見積書を添付する";
    const std::wstring section =
        GeminiReplyPromptContent::BuildReplyRequirementsSection(requirements);

    check(section.rfind(L"\n\n", 0) == 0,
        "reply requirements section starts with actual line breaks");
    check(section.find(L"\\n") == std::wstring::npos,
        "reply requirements section contains no literal backslash-n sequences");
    check(section.find(requirements) != std::wstring::npos,
        "all user-specified reply requirements are retained");
    check(section.find(L"返信を作成するユーザー（送信者側）") != std::wstring::npos,
        "reply requirements are explicitly identified as writer-side instructions");
    check(section.find(L"受信メールの差出人（返信相手）の発言・意向・希望ではありません") != std::wstring::npos,
        "writer instructions are not attributed to the recipient");
    check(section.find(L"ご意向") != std::wstring::npos &&
        section.find(L"ご希望") != std::wstring::npos,
        "recipient-intent misattribution is explicitly prohibited");
    check(section.find(L"承諾済み、合意済み、または決定済み") != std::wstring::npos,
        "proposed content is not treated as already approved");
    check(section.find(L"返信作成者からの指示") != std::wstring::npos,
        "section heading clearly identifies the instruction source");

    check(GeminiReplyPromptContent::BuildReplyRequirementsSection(L"").empty(),
        "empty reply requirements add no section");

    return failures == 0 ? 0 : 1;
}
