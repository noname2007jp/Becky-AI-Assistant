#pragma once

#include "gemini/GeminiGenerate.h"
#include "gemini/GeminiDebugLog.h"
#include "ProviderModelCatalogStore.h"
#include "ModelTokenLimits.h"
#include "GroqContextBudget.h"
#include "GroqRateLimit.h"
#include "GroqPromptReducer.h"
#include "ProviderModelEligibility.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <functional>
#include <string>
#include <utility>
#include <vector>

// Tries a small number of other models from the last successfully downloaded
// provider catalog when the selected model is unavailable or the request fails
// transiently. Credentials and prompts are never sent to another provider.
template <typename Generate>
GeminiGenerateResult GenerateWithProviderModelFallback(
    int provider,
    const std::wstring& selectedModelId,
    const std::atomic<int>* cancelState,
    const std::function<void(const std::wstring&)>& progress,
    Generate generate,
    const std::wstring& promptForEstimation = {},
    uint64_t requestedOutputTokens = 0,
    std::wstring* promptForRetry = nullptr)
{
    std::vector<ModelTokenLimits> tokenLimits;
    std::wstring tokenLimitError;
    bool tokenLimitsLoaded = false;
    uint64_t estimatedInput = 0;
    bool preflightContextLimitExceeded = false;
    if (provider == 1 && !promptForEstimation.empty() && requestedOutputTokens > 0) {
        estimatedInput = groq_context_budget::EstimateConservativeTokenCount(promptForEstimation);
        if (LoadModelTokenLimits(provider, tokenLimits, tokenLimitError) && !tokenLimits.empty()) {
            tokenLimitsLoaded = true;
            preflightContextLimitExceeded = groq_context_budget::ShouldPreflightFallback(
                tokenLimits, selectedModelId, estimatedInput, requestedOutputTokens);
        }
    }

    GeminiGenerateResult result{ false, 0, {}, L"" };
    if (preflightContextLimitExceeded) {
        result.success = false;
        result.error = L"送信前チェックで、選択モデルのコンテキスト長または生成上限を超える可能性を検出しました。";
        result.modelUsed = selectedModelId;
        if (progress)
            progress(L"送信前チェック：選択モデルの上限に対して入力が長いため、対応できる代替モデルを選択しています。");
    } else {
        result = generate(selectedModelId);
        result.modelUsed = selectedModelId;
    }

    // A Groq TPM request-size error is a hard per-request limit. Retry the
    // same model with a smaller, explicitly marked prompt before model fallback.
    bool promptWasReduced = false;
    size_t totalOmittedCharacters = 0;
    if (provider == 1 && promptForRetry &&
        groq_rate_limit::IsTpmRequestTooLarge(result.error)) {
        constexpr unsigned int kMaxPromptReductionRetries = 2;
        for (unsigned int attempt = 1; attempt <= kMaxPromptReductionRetries; ++attempt) {
            std::wstring reduced;
            size_t omitted = 0;
            if (!groq_prompt_reducer::ReducePrompt(
                    *promptForRetry, result.error, attempt, reduced, omitted))
                break;
            *promptForRetry = std::move(reduced);
            totalOmittedCharacters += omitted;
            promptWasReduced = true;
            const std::wstring reductionDetails =
                L"attempt=" + std::to_wstring(attempt) +
                L" prompt_chars=" + std::to_wstring(promptForRetry->size()) +
                L" omitted_chars=" + std::to_wstring(omitted) +
                L" cumulative_omitted_chars=" + std::to_wstring(totalOmittedCharacters);
            // Record counts and status only. Never log email text, prompts or credentials.
            LogProviderEvent(L"Groq", L"fallback", selectedModelId,
                L"TPM_REDUCE_RETRY", 0, false, 0, reductionDetails);
            if (progress)
                progress(L"GroqのTPM上限に合わせてメール内容を縮小し、同じモデルで再試行しています（" +
                    std::to_wstring(attempt) + L"/" +
                    std::to_wstring(kMaxPromptReductionRetries) + L"、累計約" +
                    std::to_wstring(totalOmittedCharacters) + L"文字を省略）");
            result = generate(selectedModelId);
            result.modelUsed = selectedModelId;
            LogProviderEvent(L"Groq", L"fallback", selectedModelId,
                L"TPM_REDUCE_RESULT", result.httpStatus, result.success, 0, result.error);
            if (result.success || result.cancelled ||
                !groq_rate_limit::IsTpmRequestTooLarge(result.error))
                break;
        }
        if (promptWasReduced && result.success)
            result.notice = L"GroqのTPM上限に合わせて入力の中間部分を約" +
                std::to_wstring(totalOmittedCharacters) +
                L"文字省略して生成しました。省略箇所は入力内に明示しています。";
        else if (promptWasReduced && !result.cancelled)
            result.error += L"\n入力を段階的に縮小（累計約" +
                std::to_wstring(totalOmittedCharacters) +
                L"文字省略）した状態で再試行しました。";
    }

    const bool contextLimitExceeded = preflightContextLimitExceeded ||
        (provider == 1 && groq_context_budget::IsContextLengthError(result.error));
    const bool tpmRequestTooLarge = provider == 1 &&
        groq_rate_limit::IsTpmRequestTooLarge(result.error);
    if (result.success || result.cancelled ||
        (cancelState && cancelState->load(std::memory_order_acquire) != 0) ||
        !(result.retryable || result.httpStatus == 404 || contextLimitExceeded || tpmRequestTooLarge))
        return result;

    std::vector<std::wstring> cachedModels;
    std::wstring catalogError;
    if (!LoadProviderModelCatalog(provider, cachedModels, catalogError) || cachedModels.empty())
    {
        result.notice = L"代替モデル一覧が保存されていないため、自動切り替えは行いませんでした。設定画面でモデル一覧を更新してください。";
        return result;
    }

    std::sort(cachedModels.begin(), cachedModels.end());
    cachedModels.erase(std::unique(cachedModels.begin(), cachedModels.end()), cachedModels.end());

    if (contextLimitExceeded) {
        if (promptWasReduced && promptForRetry)
            estimatedInput = groq_context_budget::EstimateConservativeTokenCount(*promptForRetry) + 256;
        if ((!tokenLimitsLoaded &&
             !LoadModelTokenLimits(provider, tokenLimits, tokenLimitError)) || tokenLimits.empty()) {
            result.notice = preflightContextLimitExceeded
                ? L"送信前チェックで選択モデルの上限不足を検出しましたが、代替モデルの上限情報がありません。モデル一覧を更新してから再試行してください。"
                : L"コンテキスト長超過を検出しましたが、代替モデルの上限情報がありません。モデル一覧を更新してから再試行してください。";
            return result;
        }
        if (!estimatedInput)
            estimatedInput = groq_context_budget::EstimateConservativeTokenCount(promptForEstimation);
        std::sort(cachedModels.begin(), cachedModels.end(), [&](const std::wstring& a, const std::wstring& b) {
            auto capacity = [&](const std::wstring& id) -> uint64_t {
                for (const auto& item : tokenLimits) if (item.modelId == id) return item.inputTokens;
                return 0;
            };
            return capacity(a) > capacity(b);
        });
        cachedModels.erase(std::remove_if(cachedModels.begin(), cachedModels.end(),
            [&](const std::wstring& id) {
                for (const auto& item : tokenLimits)
                    if (item.modelId == id)
                        return !groq_context_budget::HasSufficientContext(item, estimatedInput, requestedOutputTokens);
                return true;
            }), cachedModels.end());
        if (cachedModels.empty()) {
            result.notice = L"保存済み上限情報を確認しましたが、今回の入力と生成量に必要な余裕がある代替モデルがありません。引用履歴や本文を短くしてください。";
            return result;
        }
        if (progress)
            progress((preflightContextLimitExceeded
                ? L"送信前チェックで選択モデルの上限不足を検出しました。入力約"
                : L"コンテキスト長超過を検出しました。入力約") +
                std::to_wstring(estimatedInput) + L"トークンに対応できる代替モデルを選択しています。");
    }

    const std::wstring originalError = result.error;
    const unsigned long originalStatus = result.httpStatus;
    std::wstring attempted;
    unsigned int tried = 0;
    constexpr unsigned int kMaxFallbackModels = 3;

    for (const auto& candidate : cachedModels)
    {
        if (candidate == selectedModelId) continue;
        const bool eligible = provider == 1
            ? provider_model_eligibility::IsGroqChatCompletionModelEligible(candidate)
            : provider_model_eligibility::IsWorkersAIChatCompletionModelEligible(candidate);
        if (!eligible) continue;
        if (cancelState && cancelState->load(std::memory_order_acquire) != 0)
        {
            result.cancelled = true;
            result.text.clear();
            return result;
        }
        if (tried >= kMaxFallbackModels) break;

        ++tried;
        if (progress) {
            if (tpmRequestTooLarge)
                progress(L"GroqのTPM要求サイズ超過のため、別モデルを試しています（" +
                    std::to_wstring(tried) + L"/" + std::to_wstring(kMaxFallbackModels) + L"）");
            else if (contextLimitExceeded)
                progress(L"上限情報を確認した代替モデルを試しています（" +
                    std::to_wstring(tried) + L"/" + std::to_wstring(kMaxFallbackModels) + L"）");
            else
                progress(L"選択モデルでエラーが発生したため、代替モデルを試しています（" +
                    std::to_wstring(tried) + L"/" + std::to_wstring(kMaxFallbackModels) + L"）");
        }

        LogProviderEvent(L"Groq", L"fallback", candidate,
            L"MODEL_FALLBACK_START", 0, false, 0,
            L"selected_model=" + selectedModelId);
        GeminiGenerateResult alternate = generate(candidate);
        alternate.modelUsed = candidate;

        // A fallback model can have a much lower TPM/ITPM ceiling than the
        // selected model. Do not send the same oversized prompt to every
        // candidate: shrink the current user prompt and retry that candidate
        // before moving on to the next model.
        size_t candidateOmittedCharacters = 0;
        if (provider == 1 && promptForRetry) {
            constexpr unsigned int kMaxCandidateReductionRetries = 2;
            for (unsigned int reductionAttempt = 1;
                 reductionAttempt <= kMaxCandidateReductionRetries; ++reductionAttempt) {
                if (alternate.success || alternate.cancelled ||
                    !groq_rate_limit::IsTpmRequestTooLarge(alternate.error))
                    break;

                std::wstring reduced;
                size_t omitted = 0;
                if (!groq_prompt_reducer::ReducePrompt(
                        *promptForRetry, alternate.error, reductionAttempt, reduced, omitted))
                    break;

                *promptForRetry = std::move(reduced);
                candidateOmittedCharacters += omitted;
                totalOmittedCharacters += omitted;
                promptWasReduced = true;

                const std::wstring reductionDetails =
                    L"candidate=" + candidate +
                    L" attempt=" + std::to_wstring(reductionAttempt) +
                    L" prompt_chars=" + std::to_wstring(promptForRetry->size()) +
                    L" omitted_chars=" + std::to_wstring(omitted);
                LogProviderEvent(L"Groq", L"fallback", candidate,
                    L"TPM_REDUCE_RETRY", 0, false, 0, reductionDetails);
                if (progress)
                    progress(L"代替モデル「" + candidate +
                        L"」のTPM／ITPM上限に合わせて入力を縮小し、再試行しています（" +
                        std::to_wstring(reductionAttempt) + L"/" +
                        std::to_wstring(kMaxCandidateReductionRetries) + L"）");

                alternate = generate(candidate);
                alternate.modelUsed = candidate;
                LogProviderEvent(L"Groq", L"fallback", candidate,
                    L"TPM_REDUCE_RESULT", alternate.httpStatus, alternate.success, 0,
                    alternate.error);
            }
        }
        LogProviderEvent(L"Groq", L"fallback", candidate,
            L"MODEL_FALLBACK_RESULT", alternate.httpStatus, alternate.success, 0,
            alternate.error);
        if (alternate.success)
        {
            alternate.notice = tpmRequestTooLarge
                ? L"選択モデル「" + selectedModelId + L"」は1回の要求がTPM上限を超えたため、別モデル「" + candidate + L"」に切り替えて生成しました。"
                : preflightContextLimitExceeded
                    ? L"送信前チェックで選択モデル「" + selectedModelId + L"」の上限不足を検出したため、別モデル「" + candidate + L"」に切り替えて生成しました。"
                    : contextLimitExceeded
                        ? L"選択モデル「" + selectedModelId + L"」はコンテキスト長上限を超えたため、上限情報を確認した別モデル「" + candidate + L"」に切り替えて生成しました。"
                        : L"選択モデル「" + selectedModelId + L"」でエラーが発生したため、別モデル「" + candidate + L"」に切り替えて生成しました。";
            if (promptWasReduced)
                alternate.notice += L" TPM上限に合わせて入力の中間部分を約" +
                    std::to_wstring(totalOmittedCharacters) +
                    L"文字省略しています（省略マーカー付き）。";
            if (!attempted.empty())
                alternate.notice += L" 利用できなかった候補: " + attempted;
            return alternate;
        }

        if (!attempted.empty()) attempted += L"、";
        attempted += candidate + L"（";
        attempted += alternate.httpStatus
            ? L"HTTP " + std::to_wstring(alternate.httpStatus)
            : L"通信エラー";
        attempted += L"）";
        if (candidateOmittedCharacters > 0)
            attempted += L" 入力を約" + std::to_wstring(candidateOmittedCharacters) +
                L"文字縮小して再試行";
        if (!alternate.error.empty()) {
            std::wstring diagnostic = alternate.error;
            const size_t detailPos = diagnostic.find(L"詳細: ");
            if (detailPos != std::wstring::npos)
                diagnostic = diagnostic.substr(detailPos + 4);
            else {
                const size_t newline = diagnostic.find(L'\n');
                if (newline != std::wstring::npos) diagnostic = diagnostic.substr(newline + 1);
            }
            constexpr size_t kMaxDiagnosticCharacters = 220;
            if (diagnostic.size() > kMaxDiagnosticCharacters)
                diagnostic = diagnostic.substr(0, kMaxDiagnosticCharacters) + L"…";
            if (!diagnostic.empty()) attempted += L" 詳細: " + diagnostic;
        }

        // Authentication, permission and malformed-request errors are not
        // model-specific fallback conditions. Stop rather than hiding them.
        const bool alternateTpmRequestTooLarge = provider == 1 &&
            groq_rate_limit::IsTpmRequestTooLarge(alternate.error);
        const bool alternateContextLimitExceeded = provider == 1 &&
            groq_context_budget::IsContextLengthError(alternate.error);
        if (!(alternate.retryable || alternate.httpStatus == 404 || alternateTpmRequestTooLarge ||
              alternateContextLimitExceeded))
        {
            alternate.error += L"\n選択モデルのエラー: " + originalError;
            alternate.notice = L"代替モデルでも解決しないエラーが発生したため、自動切り替えを中止しました。";
            return alternate;
        }
        result = std::move(alternate);
    }

    result.success = false;
    result.text.clear();
    result.modelUsed = selectedModelId;
    result.error = L"選択モデルおよび代替モデルで応答を取得できませんでした。";
    result.error += L"\n選択モデル「" + selectedModelId + L"」";
    result.error += preflightContextLimitExceeded
        ? L"（送信前チェック）: " + originalError
        : originalStatus
            ? L"（HTTP " + std::to_wstring(originalStatus) + L"）: " + originalError
            : L"（通信エラー）: " + originalError;
    if (!attempted.empty()) result.error += L"\n代替モデルの結果: " + attempted;
    else result.error += L"\n利用可能な代替モデルがありません。モデル一覧を更新してください。";
    result.notice = tpmRequestTooLarge
        ? (promptWasReduced
            ? L"入力を約" + std::to_wstring(totalOmittedCharacters) + L"文字縮小しましたが、TPM上限を超えています。メール本文や引用履歴をさらに短くしてください。"
            : L"TPM要求サイズに対応できる代替モデルを試しましたが、生成できませんでした。メール本文や引用履歴を短くしてください。")
        : preflightContextLimitExceeded
            ? L"送信前チェックで代替モデルへの切り替えを試しましたが、生成できませんでした。"
            : contextLimitExceeded
                ? L"コンテキスト長上限に対応できる代替モデルを試しましたが、生成できませんでした。"
                : L"代替モデルへの自動切り替えを試しました。";
    return result;
}
