#pragma once

#include "settings/AIProviderSettings.h"
#include "gemini/GeminiGenerate.h"

#include <atomic>
#include <string>
#include <vector>

namespace cross_provider_fallback
{
inline const wchar_t* ProviderName(AIProvider provider)
{
    switch (provider)
    {
    case AIProvider::Groq: return L"Groq";
    case AIProvider::WorkersAI: return L"Cloudflare Workers AI";
    case AIProvider::Gemini:
    default: return L"Gemini";
    }
}

inline bool IsConfigured(AIProvider provider, const AIProviderSettings& settings)
{
    switch (provider)
    {
    case AIProvider::Gemini:
        return !settings.geminiApiKey.empty() && !settings.geminiModel.empty();
    case AIProvider::Groq:
        return !settings.groqApiKey.empty() && !settings.groqModel.empty();
    case AIProvider::WorkersAI:
        return !settings.workersAccountId.empty() &&
            !settings.workersApiToken.empty() && !settings.workersModel.empty();
    default:
        return false;
    }
}

inline bool IsWorthTryingAnotherProvider(const GeminiGenerateResult& result)
{
    if (result.cancelled) return false;
    if (result.retryable || result.httpStatus == 408 || result.httpStatus == 429 ||
        (result.httpStatus >= 500 && result.httpStatus <= 599))
        return true;

    const std::wstring& error = result.error;
    const wchar_t* markers[] = {
        L"tokens per day", L"tokens per minute", L"input tokens per minute",
        L"TPD", L"TPM", L"ITPM", L"rate limit", L"Rate limit",
        L"temporarily unavailable", L"service unavailable",
        L"context_length_exceeded", L"Please reduce the length of the messages"
    };
    for (const auto* marker : markers)
        if (error.find(marker) != std::wstring::npos) return true;
    return false;
}

inline std::wstring FailureReason(const GeminiGenerateResult& result)
{
    if (result.httpStatus == 429 || result.error.find(L"tokens per day") != std::wstring::npos ||
        result.error.find(L"rate limit") != std::wstring::npos ||
        result.error.find(L"Rate limit") != std::wstring::npos)
        return L"API利用上限またはレート制限";
    if (result.httpStatus >= 500 && result.httpStatus <= 599)
        return L"APIサービス側の障害（HTTP " + std::to_wstring(result.httpStatus) + L"）";
    if (result.httpStatus == 408 || result.retryable)
        return L"通信タイムアウトまたは一時的な通信障害";
    return L"モデルの入力上限";
}

template <typename Generate, typename Confirm>
GeminiGenerateResult GenerateWithCrossProviderFallback(
    AIProvider primary,
    const AIProviderSettings& settings,
    Generate generate,
    Confirm confirm,
    const std::atomic<int>* cancelState = nullptr)
{
    GeminiGenerateResult result = generate(primary);
    result.providerUsed = ProviderName(primary);
    if (result.success || result.cancelled ||
        settings.crossProviderFallbackMode == CrossProviderFallbackMode::Disabled ||
        !IsWorthTryingAnotherProvider(result))
        return result;

    const std::vector<AIProvider> candidates = {
        AIProvider::Gemini, AIProvider::Groq, AIProvider::WorkersAI
    };
    const std::wstring reason = FailureReason(result);
    std::wstring attempted;
    bool hadCandidate = false;

    for (AIProvider candidate : candidates)
    {
        if (candidate == primary || !IsConfigured(candidate, settings))
            continue;
        hadCandidate = true;
        if (cancelState && cancelState->load(std::memory_order_acquire) != 0)
        {
            result.cancelled = true;
            result.text.clear();
            return result;
        }

        if (settings.crossProviderFallbackMode == CrossProviderFallbackMode::Confirm)
        {
            if (!confirm(primary, candidate, reason))
            {
                result.notice = L"別のAIサービスへの切り替えはキャンセルされました。";
                return result;
            }
        }

        GeminiGenerateResult alternate = generate(candidate);
        if (alternate.success)
        {
            alternate.providerUsed = ProviderName(candidate);
            const std::wstring switchNotice =
                (settings.crossProviderFallbackMode == CrossProviderFallbackMode::Automatic
                    ? L"自動切り替え：" : L"確認後に切り替え：") +
                std::wstring(ProviderName(primary)) + L" → " + ProviderName(candidate) +
                L"（" + reason + L"）。";
            alternate.notice = switchNotice +
                (alternate.notice.empty() ? L"" : L" " + alternate.notice);
            if (!attempted.empty())
                alternate.notice += L" 先に試した候補: " + attempted;
            return alternate;
        }

        if (alternate.cancelled)
            return alternate;

        if (!attempted.empty()) attempted += L"、";
        attempted += ProviderName(candidate);
        attempted += alternate.httpStatus
            ? L"（HTTP " + std::to_wstring(alternate.httpStatus) + L"）"
            : L"（通信エラー）";

        // Provider credentials and model catalogs are independent. A failed
        // candidate (including an authentication or unsupported-model error)
        // must not prevent trying another configured provider.
    }

    if (hadCandidate)
        result.error += L"\n別のAIサービスも試しましたが、応答を取得できませんでした: " + attempted;
    else
        result.notice = L"切り替え可能な別のAIサービスが設定されていません。";
    return result;
}
}
