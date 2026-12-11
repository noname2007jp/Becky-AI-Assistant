#include "settings/AIProviderSettingsCodec.h"
#include "providers/CrossProviderFallback.h"

#include <iostream>
#include <vector>
#include <string>

namespace
{
int failures = 0;
void Check(bool condition, const char* name)
{
    if (!condition) { std::cerr << "[FAIL] " << name << "\n"; ++failures; }
    else std::cout << "[PASS] " << name << "\n";
}
}

int main()
{
    AIProviderSettings original;
    original.provider = AIProvider::WorkersAI;
    original.route = AIConnectionRoute::CloudflareAIGateway;
    original.crossProviderFallbackMode = CrossProviderFallbackMode::Automatic;
    original.geminiApiKey = L"legacy-gemini-key";
    original.geminiModel = L"gemini-3.5-flash-lite";
    original.groqApiKey = L"groq-key";
    original.groqModel = L"llama-model";
    original.workersAccountId = L"account-123";
    original.workersApiToken = L"workers-token";
    original.workersModel = L"@cf/model";
    original.cloudflareAccountId = L"cf-account";
    original.cloudflareGatewayId = L"mail-gateway";
    original.cloudflareApiToken = L"cf-token";
    original.gatewayRequestLogging = false;
    original.gatewayCacheEnabled = false;
    original.promptSummaryInstruction = L"要点を3つにまとめる";
    original.promptReplyInstruction = L"丁寧で簡潔にする";
    original.promptConsultInstruction = L"結論から回答する";
    original.promptProofreadInstruction = L"原文の意味を変えない";
    original.promptComposeInstruction = L"日本語で作成する";

    std::vector<std::uint8_t> encoded;
    Check(AIProviderSettingsCodec::Encode(original, encoded), "encode valid settings");
    AIProviderSettings decoded;
    Check(AIProviderSettingsCodec::Decode(encoded.data(), encoded.size(), decoded),
          "decode valid settings");
    Check(decoded.provider == original.provider && decoded.route == original.route,
          "provider and route round-trip");
    Check(decoded.crossProviderFallbackMode == CrossProviderFallbackMode::Automatic,
          "cross-provider fallback mode round-trip");

    AIProviderSettings fallbackSettings;
    fallbackSettings.crossProviderFallbackMode = CrossProviderFallbackMode::Automatic;
    fallbackSettings.geminiApiKey = L"gemini-key";
    fallbackSettings.geminiModel = L"gemini-model";
    fallbackSettings.groqApiKey = L"groq-key";
    fallbackSettings.groqModel = L"groq-model";
    fallbackSettings.workersAccountId = L"workers-account";
    fallbackSettings.workersApiToken = L"workers-token";
    fallbackSettings.workersModel = L"workers-model";
    int generateCalls = 0;
    int confirmCalls = 0;
    auto generate = [&](AIProvider provider) {
        ++generateCalls;
        GeminiGenerateResult result{ false, 429, {}, L"Rate limit reached" };
        if (provider == AIProvider::Gemini) {
            result.success = true;
            result.httpStatus = 200;
            result.text = L"fallback result";
            result.modelUsed = L"gemini-model";
        }
        return result;
    };
    auto confirm = [&](AIProvider, AIProvider, const std::wstring&) {
        ++confirmCalls;
        return true;
    };
    auto fallbackResult = cross_provider_fallback::GenerateWithCrossProviderFallback(
        AIProvider::Groq, fallbackSettings, generate, confirm);
    Check(fallbackResult.success && fallbackResult.providerUsed == L"Gemini",
          "automatic cross-provider fallback succeeds on configured Gemini");
    Check(fallbackResult.notice.find(L"自動切り替え") != std::wstring::npos,
          "automatic cross-provider fallback is clearly reported");
    Check(confirmCalls == 0 && generateCalls == 2,
          "automatic mode does not prompt and tries primary plus fallback");

    fallbackSettings.crossProviderFallbackMode = CrossProviderFallbackMode::Confirm;
    generateCalls = 0;
    confirmCalls = 0;
    auto decline = [&](AIProvider, AIProvider, const std::wstring&) {
        ++confirmCalls;
        return false;
    };
    fallbackResult = cross_provider_fallback::GenerateWithCrossProviderFallback(
        AIProvider::Groq, fallbackSettings, generate, decline);
    Check(!fallbackResult.success && confirmCalls == 1 && generateCalls == 1,
          "confirmation mode stops when the user declines");
    Check(fallbackResult.notice.find(L"キャンセル") != std::wstring::npos,
          "declined switch is reported");

    fallbackSettings.crossProviderFallbackMode = CrossProviderFallbackMode::Automatic;
    generateCalls = 0;
    auto tryAllProviders = [&](AIProvider provider) {
        ++generateCalls;
        GeminiGenerateResult result{ false,
            provider == AIProvider::Groq ? 429ul : 401ul,
            {}, provider == AIProvider::Groq ? L"Rate limit reached" : L"Invalid API key" };
        if (provider == AIProvider::WorkersAI) {
            result.success = true;
            result.httpStatus = 200;
            result.text = L"workers result";
            result.modelUsed = L"workers-model";
        }
        return result;
    };
    fallbackResult = cross_provider_fallback::GenerateWithCrossProviderFallback(
        AIProvider::Groq, fallbackSettings, tryAllProviders, confirm);
    Check(fallbackResult.success && fallbackResult.providerUsed == L"Cloudflare Workers AI",
          "tries next configured provider after an independent candidate credential failure");
    Check(generateCalls == 3,
          "tries primary and both configured alternatives until one succeeds");

    fallbackSettings.crossProviderFallbackMode = CrossProviderFallbackMode::Disabled;
    generateCalls = 0;
    fallbackResult = cross_provider_fallback::GenerateWithCrossProviderFallback(
        AIProvider::Groq, fallbackSettings, generate, confirm);
    Check(!fallbackResult.success && generateCalls == 1,
          "disabled mode does not call another provider");
    Check(decoded.groqApiKey == original.groqApiKey &&
          decoded.workersApiToken == original.workersApiToken &&
          decoded.cloudflareApiToken == original.cloudflareApiToken,
          "credentials round-trip");
    Check(decoded.geminiModel == original.geminiModel &&
          decoded.workersModel == original.workersModel,
          "model IDs round-trip");
    Check(decoded.promptSummaryInstruction == original.promptSummaryInstruction &&
          decoded.promptReplyInstruction == original.promptReplyInstruction &&
          decoded.promptConsultInstruction == original.promptConsultInstruction &&
          decoded.promptProofreadInstruction == original.promptProofreadInstruction &&
          decoded.promptComposeInstruction == original.promptComposeInstruction,
          "per-feature prompt instructions round-trip");
    Check(!decoded.gatewayRequestLogging && !decoded.gatewayCacheEnabled,
          "privacy settings default to off");

    AIProviderSettings legacySettings = original;
    legacySettings.promptSummaryInstruction.clear();
    legacySettings.promptReplyInstruction.clear();
    legacySettings.promptConsultInstruction.clear();
    legacySettings.promptProofreadInstruction.clear();
    legacySettings.promptComposeInstruction.clear();
    std::vector<std::uint8_t> legacyV2;
    Check(AIProviderSettingsCodec::Encode(legacySettings, legacyV2), "encode legacy settings fixture");
    legacyV2[4] = 2;
    legacyV2[5] = legacyV2[6] = legacyV2[7] = 0;
    legacyV2.resize(legacyV2.size() - 5 * sizeof(std::uint32_t));
    Check(AIProviderSettingsCodec::Decode(legacyV2.data(), legacyV2.size(), decoded), "decode legacy version 2 settings");
    Check(decoded.promptSummaryInstruction.empty() && decoded.promptComposeInstruction.empty(), "legacy settings default custom prompts to empty");

    auto legacyV1 = legacyV2;
    legacyV1.erase(legacyV1.begin() + 24, legacyV1.begin() + 28);
    legacyV1[4] = 1;
    Check(AIProviderSettingsCodec::Decode(legacyV1.data(), legacyV1.size(), decoded),
          "decode legacy version 1 settings");
    Check(decoded.crossProviderFallbackMode == CrossProviderFallbackMode::Confirm,
          "legacy settings default to confirmation before provider switch");

    auto truncated = encoded;
    truncated.pop_back();
    Check(!AIProviderSettingsCodec::Decode(truncated.data(), truncated.size(), decoded),
          "reject truncated data");

    auto badVersion = encoded;
    badVersion[4] = 99;
    Check(!AIProviderSettingsCodec::Decode(badVersion.data(), badVersion.size(), decoded),
          "reject unknown format version");

    AIProviderSettings invalid;
    invalid.provider = static_cast<AIProvider>(99);
    Check(!AIProviderSettingsCodec::Encode(invalid, encoded), "reject invalid provider");

    if (failures) std::cerr << failures << " test(s) failed\n";
    return failures == 0 ? 0 : 1;
}
