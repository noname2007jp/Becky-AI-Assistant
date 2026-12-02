#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Token limits are provider-reported metadata. Zero means unknown, never unlimited.
struct ModelTokenLimits
{
    int provider = 0; // 0=Gemini, 1=Groq, 2=Workers AI
    std::wstring modelId;
    uint64_t inputTokens = 0;
    uint64_t outputTokens = 0;
    std::wstring source;
};

// Parses only documented numeric fields from provider model-catalog responses.
bool ParseModelTokenLimits(int provider, const std::string& json,
    std::vector<ModelTokenLimits>& limits);

// Persists metadata independently from the model-ID catalog.
bool SaveModelTokenLimits(int provider, const std::vector<ModelTokenLimits>& limits,
    std::wstring& error);
bool LoadModelTokenLimits(int provider, std::vector<ModelTokenLimits>& limits,
    std::wstring& error);
bool FindModelTokenLimits(int provider, const std::wstring& modelId,
    ModelTokenLimits& limits, std::wstring& error);
