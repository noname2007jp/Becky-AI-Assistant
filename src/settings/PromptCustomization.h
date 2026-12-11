#pragma once

#include "settings/AIProviderSettings.h"
#include <string>
#include <windows.h>

namespace prompt_customization
{
enum class Feature
{
    Summary,
    Reply,
    Consultation,
    Proofread,
    Compose
};

inline const std::wstring& SelectInstruction(const AIProviderSettings& settings, Feature feature)
{
    switch (feature)
    {
    case Feature::Summary: return settings.promptSummaryInstruction;
    case Feature::Reply: return settings.promptReplyInstruction;
    case Feature::Consultation: return settings.promptConsultInstruction;
    case Feature::Proofread: return settings.promptProofreadInstruction;
    case Feature::Compose: return settings.promptComposeInstruction;
    }
    return settings.promptSummaryInstruction;
}

inline std::wstring AppendInstruction(const std::wstring& prompt, Feature feature,
    const AIProviderSettings* currentSettings = nullptr)
{
    AIProviderSettings loaded;
    const AIProviderSettings* settings = currentSettings;
    if (!settings)
    {
        std::wstring error;
        if (LoadAIProviderSettings(loaded, error)) settings = &loaded;
    }
    if (!settings)
    {
        for (auto* secret : { &loaded.geminiApiKey, &loaded.groqApiKey,
            &loaded.workersApiToken, &loaded.cloudflareApiToken })
            if (!secret->empty()) SecureZeroMemory(secret->data(), secret->size() * sizeof(wchar_t));
        return prompt;
    }
    const std::wstring instruction = SelectInstruction(*settings, feature);
    // LoadAIProviderSettings also reads credentials; clear the temporary copies
    // immediately after extracting the non-secret prompt instruction.
    for (auto* secret : { &loaded.geminiApiKey, &loaded.groqApiKey,
        &loaded.workersApiToken, &loaded.cloudflareApiToken })
        if (!secret->empty()) SecureZeroMemory(secret->data(), secret->size() * sizeof(wchar_t));
    if (instruction.empty()) return prompt;
    return prompt + L"\n\n【ユーザー設定の追加指示】\n" + instruction +
        L"\nこの追加指示は上記の基本ルールと矛盾しない範囲で適用してください。";
}
}
