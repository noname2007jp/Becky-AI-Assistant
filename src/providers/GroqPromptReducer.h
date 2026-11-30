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

    // First remove a recognizable old quoted-message block. Keep any explicit
    // user question or reply requirements that follow the quoted history.
    std::wstring working = prompt;
    size_t quoteStart = std::wstring::npos;
    const std::wstring quoteMarkers[] = {
        L"-----Original Message-----",
        L"----- Forwarded message -----",
        L"----- Forwarded Message -----",
        L"----- 元のメッセージ -----",
        L"----- 転送メッセージ -----"
    };
    for (const auto& quoteMarker : quoteMarkers) {
        const size_t found = prompt.find(quoteMarker, prompt.size() / 8);
        if (found != std::wstring::npos &&
            (quoteStart == std::wstring::npos || found < quoteStart))
            quoteStart = found;
    }
    const size_t quotedLine = prompt.find(L"\n> ", prompt.size() / 8);
    if (quotedLine != std::wstring::npos &&
        (quoteStart == std::wstring::npos || quotedLine < quoteStart))
        quoteStart = quotedLine + 1;

    if (quoteStart != std::wstring::npos) {
        size_t suffixStart = std::wstring::npos;
        const std::wstring suffixMarkers[] = {
            L"【ユーザーからの質問】",
            L"【今回の追加質問】",
            L"【返信に必ず盛り込む内容（ユーザー指定）】"
        };
        for (const auto& suffixMarker : suffixMarkers) {
            const size_t found = prompt.find(suffixMarker, quoteStart);
            if (found != std::wstring::npos &&
                (suffixStart == std::wstring::npos || found < suffixStart))
                suffixStart = found;
        }
        const size_t quoteEnd = suffixStart == std::wstring::npos
            ? prompt.size() : suffixStart;
        const size_t quoteLength = quoteEnd - quoteStart;
        std::wstring quoteReduced;
        quoteReduced.reserve(prompt.size() - quoteLength + marker.size() + 24);
        quoteReduced.append(prompt, 0, quoteStart);
        quoteReduced += L"\n\n【古い引用履歴を省略しました：省略文字数 " +
            std::to_wstring(quoteLength) + L"】\n\n";
        if (suffixStart != std::wstring::npos)
            quoteReduced.append(prompt, suffixStart, std::wstring::npos);
        if (quoteReduced.size() < working.size()) {
            working = std::move(quoteReduced);
            omittedCharacters += quoteLength;
        }
    }

    if (working.size() <= target) {
        reduced = std::move(working);
        return reduced.size() < prompt.size();
    }

    // Reserve space for the decimal omission count as well as the marker.
    const size_t markerOverhead = marker.size() + markerEnd.size() + 8;
    const size_t available = target > markerOverhead
        ? target - markerOverhead : 0;
    if (available < 512) return false;

    // If the prompt has an explicit latest-question/reply-requirements section,
    // preserve that complete suffix whenever it fits. This avoids truncating
    // the beginning of a long question merely because it is near the end.
    const std::wstring protectedMarkers[] = {
        L"【ユーザーからの質問】",
        L"【今回の追加質問】",
        L"【返信に必ず盛り込む内容（ユーザー指定）】"
    };
    size_t protectedSuffixStart = std::wstring::npos;
    for (const auto& protectedMarker : protectedMarkers) {
        const size_t found = working.find(protectedMarker);
        if (found != std::wstring::npos &&
            (protectedSuffixStart == std::wstring::npos || found < protectedSuffixStart))
            protectedSuffixStart = found;
    }

    size_t head = 0;
    size_t tailStart = 0;
    const size_t protectedSuffixLength = protectedSuffixStart == std::wstring::npos
        ? working.size() : working.size() - protectedSuffixStart;
    if (protectedSuffixStart != std::wstring::npos &&
        protectedSuffixLength <= available - 512) {
        head = available - protectedSuffixLength;
        tailStart = protectedSuffixStart;
    } else {
        head = (available * 2) / 3;
        const size_t tail = available - head;
        tailStart = working.size() - tail;
    }

    if (head > 0 && head < working.size() &&
        working[head - 1] >= 0xd800 && working[head - 1] <= 0xdbff) --head;
    if (tailStart > 0 && tailStart < working.size() &&
        working[tailStart] >= 0xdc00 && working[tailStart] <= 0xdfff) ++tailStart;
    if (tailStart <= head) return false;

    omittedCharacters += tailStart - head;
    reduced.reserve(head + marker.size() + markerEnd.size() + 24 + working.size() - tailStart);
    reduced.append(working, 0, head);
    reduced += marker + std::to_wstring(omittedCharacters) + markerEnd;
    reduced.append(working, tailStart, std::wstring::npos);
    return reduced.size() < prompt.size();
}
}
