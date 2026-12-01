#include "providers/GroqContextBudget.h"
#include "providers/GroqRateLimit.h"
#include "providers/GroqPromptReducer.h"

#include <string>

int main()
{
    using namespace groq_context_budget;
    const uint64_t ascii = EstimateConservativeTokenCount(L"abcdefgh");
    if (ascii != 34) return 1; // 32 framing + two ASCII tokens.

    const uint64_t japanese = EstimateConservativeTokenCount(L"日本語");
    if (japanese != 38) return 2; // 32 framing + two tokens per UTF-16 unit.

    ModelTokenLimits enough;
    enough.provider = 1;
    enough.modelId = L"large-context";
    enough.inputTokens = 131072;
    enough.outputTokens = 4096;
    if (!HasSufficientContext(enough, 10000, 768)) return 3;

    ModelTokenLimits tooSmall = enough;
    tooSmall.inputTokens = 10000;
    tooSmall.modelId = L"small-context";
    if (HasSufficientContext(tooSmall, 10000, 768)) return 4;

    ModelTokenLimits unknown = enough;
    unknown.inputTokens = 0;
    unknown.modelId = L"unknown-context";
    if (HasSufficientContext(unknown, 100, 768)) return 5;

    std::vector<ModelTokenLimits> catalog = { tooSmall, enough, unknown };
    if (!ShouldPreflightFallback(catalog, L"small-context", 10000, 768)) return 10;
    if (ShouldPreflightFallback(catalog, L"large-context", 10000, 768)) return 11;
    if (ShouldPreflightFallback(catalog, L"unknown-context", 100, 768)) return 12;
    if (ShouldPreflightFallback(catalog, L"not-in-catalog", 100, 768)) return 13;

    ModelTokenLimits outputTooSmall = enough;
    outputTooSmall.outputTokens = 512;
    if (HasSufficientContext(outputTooSmall, 100, 768)) return 6;

    if (!IsContextLengthError(L"Groqモデルのコンテキスト長上限を超えています。詳細: Please reduce the length of the messages or completion.")) return 7;
    if (!IsContextLengthError(L"context_length_exceeded")) return 8;
    if (IsContextLengthError(L"Invalid API key")) return 9;

    const std::wstring oversizedTpm =
        L"Request too large for model `openai/gpt-oss-120b` in organization "
        L"`org_example` service tier `on_demand` on tokens per minute (TPM): "
        L"Limit 8000, Requested 11786, please reduce your message size and try again.";
    if (!groq_rate_limit::IsTpmRequestTooLarge(oversizedTpm)) return 14;
    if (!groq_rate_limit::IsTpmRequestTooLarge(
        L"request too large for model x on TOKENS PER MINUTE (TPM): Limit 8000, Requested 9000")) return 15;
    if (groq_rate_limit::IsTpmRequestTooLarge(
        L"Rate limit reached. Please try again in 10 seconds.")) return 16;
    if (groq_rate_limit::IsTpmRequestTooLarge(
        L"Please reduce the length of the messages or completion.")) return 17;

    const std::wstring itpmError =
        L"Request too large for model `qwen/qwen3.8-27b` on input tokens per minute (ITPM): "
        L"Limit 7000, Requested 14929, please reduce your message size and try again.";
    if (!groq_rate_limit::IsTpmRequestTooLarge(itpmError)) return 37;
    if (!groq_prompt_reducer::ParseTpmRequestSize(itpmError, parsed)) return 38;
    if (parsed.limit != 7000 || parsed.requested != 14929) return 39;

    groq_prompt_reducer::TpmRequestSize parsed;
    const std::wstring tpmError =
        L"Request too large for model x on tokens per minute (TPM): Limit 8000, Requested 11708";
    if (!groq_prompt_reducer::ParseTpmRequestSize(tpmError, parsed)) return 18;
    if (parsed.limit != 8000 || parsed.requested != 11708) return 19;
    if (groq_prompt_reducer::ParseTpmRequestSize(
        L"Rate limit reached. Please try again in 10 seconds.", parsed)) return 20;

    std::wstring original;
    original.reserve(30000);
    original += L"CURRENT MESSAGE START:";
    for (int i = 0; i < 12000; ++i) original += L"本文データ";
    original += L"\nLATEST QUESTION MUST REMAIN";
    const std::wstring unchanged = original;
    std::wstring reduced;
    size_t omitted = 0;
    if (!groq_prompt_reducer::ReducePrompt(original, tpmError, 1, reduced, omitted)) return 21;
    if (reduced.size() >= original.size() || omitted == 0) return 22;
    if (original != unchanged) return 23;
    if (reduced.find(L"CURRENT MESSAGE START:") != 0) return 24;
    if (reduced.find(L"LATEST QUESTION MUST REMAIN") == std::wstring::npos) return 25;
    if (reduced.find(L"TPM上限に合わせて中間部分を省略しました") == std::wstring::npos) return 26;

    std::wstring reducedAgain;
    size_t omittedAgain = 0;
    if (!groq_prompt_reducer::ReducePrompt(reduced, tpmError, 2,
            reducedAgain, omittedAgain)) return 27;
    if (reducedAgain.size() >= reduced.size() || omittedAgain == 0) return 28;

    std::wstring quotedPrompt = L"CURRENT EMAIL AND PROMPT:";
    for (int i = 0; i < 1000; ++i) quotedPrompt += L"最新の受信本文。";
    quotedPrompt += L"\n-----Original Message-----\nOLD QUOTED HISTORY MUST BE REMOVED";
    for (int i = 0; i < 2000; ++i) quotedPrompt += L"過去の引用メール。";
    quotedPrompt += L"\n\n【今回の追加質問】LATEST QUESTION MUST REMAIN";
    std::wstring quotedReduced;
    size_t quotedOmitted = 0;
    if (!groq_prompt_reducer::ReducePrompt(
            quotedPrompt, tpmError, 1, quotedReduced, quotedOmitted)) return 29;
    if (quotedReduced.find(L"古い引用履歴を省略しました") == std::wstring::npos) return 30;
    if (quotedReduced.find(L"OLD QUOTED HISTORY MUST BE REMOVED") != std::wstring::npos) return 31;
    if (quotedReduced.find(L"LATEST QUESTION MUST REMAIN") == std::wstring::npos) return 32;

    // A long latest question must remain intact when the earlier mail body is
    // the part that can be safely omitted.
    std::wstring longQuestionPrompt = L"CURRENT MAIL START:";
    for (int i = 0; i < 5000; ++i) longQuestionPrompt += L"本文";
    longQuestionPrompt += L"\n【今回の追加質問】";
    for (int i = 0; i < 1200; ++i) longQuestionPrompt += L"質問";
    longQuestionPrompt += L"QUESTION-END";
    const size_t latestQuestionStart = longQuestionPrompt.find(L"【今回の追加質問】");
    const std::wstring latestQuestion = longQuestionPrompt.substr(latestQuestionStart);
    std::wstring longQuestionReduced;
    size_t longQuestionOmitted = 0;
    if (!groq_prompt_reducer::ReducePrompt(longQuestionPrompt, tpmError, 1,
            longQuestionReduced, longQuestionOmitted)) return 33;
    if (longQuestionReduced.find(latestQuestion) == std::wstring::npos) return 34;
    if (longQuestionReduced.find(L"CURRENT MAIL START:") != 0) return 35;
    if (longQuestionOmitted == 0) return 36;

    return 0;
}
