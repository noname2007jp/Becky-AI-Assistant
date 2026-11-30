#pragma once

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <string>

namespace groq_prompt_reducer
{
struct TpmRequestSize
{
    uint64_t limit = 0;
    uint64_t requested = 0;
};

inline bool ParseTpmRequestSize(const std::wstring& error, TpmRequestSize& parsed)
{
    parsed = {};
    const std::wstring limitMarker = L"Limit ";
    const std::wstring requestedMarker = L"Requested ";
    const size_t limitPos = error.find(limitMarker);
    if (limitPos == std::wstring::npos) return false;
    const wchar_t* limitBegin = error.c_str() + limitPos + limitMarker.size();
    wchar_t* limitEnd = nullptr;
    const unsigned long long limit = std::wcstoull(limitBegin, &limitEnd, 10);
    if (limitEnd == limitBegin || limit == 0) return false;

    const size_t requestedPos = error.find(requestedMarker,
        static_cast<size_t>(limitEnd - error.c_str()));
    if (requestedPos == std::wstring::npos) return false;
    const wchar_t* requestedBegin = error.c_str() + requestedPos + requestedMarker.size();
    wchar_t* requestedEnd = nullptr;
    const unsigned long long requested = std::wcstoull(requestedBegin, &requestedEnd, 10);
    if (requestedEnd == requestedBegin || requested <= limit) return false;

    parsed.limit = static_cast<uint64_t>(limit);
    parsed.requested = static_cast<uint64_t>(requested);
    return true;
}

// Keep the beginning (current message/context) and end (latest question or
// reply requirements), marking the omitted middle explicitly. This is a
// conservative character-level fallback, not a tokenizer.
inline bool ReducePrompt(const std::wstring& prompt, const std::wstring& error,
    unsigned int attempt, std::wstring& reduced, size_t& omittedCharacters)
{
    reduced.clear();
    omittedCharacters = 0;
    TpmRequestSize size;
    if (prompt.size() < 1200 || !ParseTpmRequestSize(error, size)) return false;

    // Aim below the reported TPM cap to leave room for message framing and
    // tokenizer variance. The provider's Requested value is authoritative
    // for the failed request; this ratio is only used to size the next input.
    const double targetRatio = 0.82 * static_cast<double>(size.limit) /
        static_cast<double>(size.requested);
    const double attemptFactor = attempt > 1 ? 0.82 : 1.0;
    const double ratio = (std::max)(0.12, (std::min)(0.85, targetRatio * attemptFactor));
    size_t target = static_cast<size_t>(static_cast<double>(prompt.size()) * ratio);
    target = (std::max)(static_cast<size_t>(1024), target);
    if (target >= prompt.size()) return false;

    static const std::wstring marker =
        L"\n\n【TPM上限に合わせて中間部分を省略しました：省略文字数 ";
    const std::wstring markerEnd = L"】\n\n";
    const size_t available = target > marker.size() + markerEnd.size()
        ? target - marker.size() - markerEnd.size() : 0;
    if (available < 512) return false;

    size_t head = (available * 2) / 3;
    size_t tail = available - head;
    if (head > 0 && head < prompt.size() &&
        prompt[head - 1] >= 0xd800 && prompt[head - 1] <= 0xdbff) --head;
    size_t tailStart = prompt.size() - tail;
    if (tailStart > 0 && tailStart < prompt.size() &&
        prompt[tailStart] >= 0xdc00 && prompt[tailStart] <= 0xdfff) ++tailStart;
    if (tailStart <= head) return false;

    omittedCharacters = tailStart - head;
    reduced.reserve(head + marker.size() + markerEnd.size() + 24 + prompt.size() - tailStart);
    reduced.append(prompt, 0, head);
    reduced += marker + std::to_wstring(omittedCharacters) + markerEnd;
    reduced.append(prompt, tailStart, std::wstring::npos);
    return reduced.size() < prompt.size();
}
}
