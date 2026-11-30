#pragma once

#include <string>

namespace groq_rate_limit
{
// Groq returns this 429 variant when a single request itself exceeds the
// model's per-minute token allowance. Waiting cannot make the same payload fit.
inline bool IsTpmRequestTooLarge(const std::wstring& error)
{
    std::wstring normalized = error;
    for (wchar_t& ch : normalized)
        if (ch >= L'A' && ch <= L'Z')
            ch = static_cast<wchar_t>(ch - L'A' + L'a');

    return normalized.find(L"request too large for model") != std::wstring::npos &&
        (normalized.find(L"tokens per minute (tpm)") != std::wstring::npos ||
         normalized.find(L"tokens per minute") != std::wstring::npos);
}
}
