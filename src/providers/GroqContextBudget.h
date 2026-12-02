#pragma once

#include "ModelTokenLimits.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

namespace groq_context_budget
{
// Deliberately conservative estimate: ASCII runs are budgeted at four
// characters per token; each non-ASCII UTF-16 code unit is budgeted at two.
// This is a guardrail, not a provider tokenizer or an exact token count.
inline uint64_t EstimateConservativeTokenCount(const std::wstring& text)
{
    uint64_t tokens = 32; // Message framing and tokenizer overhead.
    uint64_t asciiRun = 0;
    for (wchar_t ch : text) {
        if (static_cast<unsigned int>(ch) <= 0x7f) {
            ++asciiRun;
        } else {
            if (asciiRun) {
                tokens += (asciiRun + 3) / 4;
                asciiRun = 0;
            }
            tokens += 2;
        }
    }
    if (asciiRun) tokens += (asciiRun + 3) / 4;
    return tokens;
}

inline uint64_t RequiredContextTokens(uint64_t estimatedInput, uint64_t outputTokens)
{
    const uint64_t margin = (std::max)(uint64_t(512), estimatedInput / 5);
    if (estimatedInput > (std::numeric_limits<uint64_t>::max)() - outputTokens - margin)
        return (std::numeric_limits<uint64_t>::max)();
    return estimatedInput + outputTokens + margin;
}

inline bool HasSufficientContext(const ModelTokenLimits& limits,
    uint64_t estimatedInput, uint64_t outputTokens)
{
    if (!limits.inputTokens) return false; // Unknown context window is not safe.
    if (limits.outputTokens && outputTokens > limits.outputTokens) return false;
    return limits.inputTokens >= RequiredContextTokens(estimatedInput, outputTokens);
}

// Preflight only when the selected model has a known context window. Unknown
// metadata must not prevent the provider from making the authoritative decision.
inline bool ShouldPreflightFallback(const std::vector<ModelTokenLimits>& limits,
    const std::wstring& selectedModelId, uint64_t estimatedInput, uint64_t outputTokens)
{
    for (const auto& item : limits) {
        if (item.modelId != selectedModelId || !item.inputTokens) continue;
        return !HasSufficientContext(item, estimatedInput, outputTokens);
    }
    return false;
}

inline bool IsContextLengthError(const std::wstring& error)
{
    std::wstring normalized = error;
    for (wchar_t& ch : normalized)
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    return normalized.find(L"コンテキスト長上限を超えています") != std::wstring::npos ||
        normalized.find(L"reduce the length of the messages") != std::wstring::npos ||
        normalized.find(L"context_length_exceeded") != std::wstring::npos ||
        normalized.find(L"maximum context length") != std::wstring::npos ||
        normalized.find(L"prompt is too long") != std::wstring::npos ||
        normalized.find(L"input is too long") != std::wstring::npos ||
        normalized.find(L"too many tokens") != std::wstring::npos;
}
}
