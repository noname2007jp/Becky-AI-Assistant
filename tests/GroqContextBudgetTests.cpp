#include "providers/GroqContextBudget.h"
#include "providers/GroqRateLimit.h"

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

    return 0;
}
