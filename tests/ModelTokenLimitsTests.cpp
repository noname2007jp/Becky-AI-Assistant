#include "providers/ModelTokenLimits.h"
#include <string>
#include <vector>

int main()
{
    std::vector<ModelTokenLimits> limits;
    const std::string gemini = R"({"models":[
      {"name":"models/gemini-test","inputTokenLimit":1048576,"outputTokenLimit":8192},
      {"name":"models/gemini-unknown","displayName":"Unknown"}
    ]})";
    if (!ParseModelTokenLimits(0, gemini, limits) || limits.size() != 1) return 1;
    if (limits[0].modelId != L"gemini-test" ||
        limits[0].inputTokens != 1048576 || limits[0].outputTokens != 8192) return 2;

    const std::string groq = R"({"data":[
      {"id":"llama-3.3-70b-versatile","context_window":131072,"max_completion_tokens":32768},
      {"id":"model-without-metadata"}
    ]})";
    if (!ParseModelTokenLimits(1, groq, limits) || limits.size() != 1) return 3;
    if (limits[0].modelId != L"llama-3.3-70b-versatile" ||
        limits[0].inputTokens != 131072 || limits[0].outputTokens != 32768) return 4;

    // Workers AI metadata is optional. Unknown limits must not be fabricated.
    const std::string workers = R"({"result":[
      {"name":"@cf/example/model","task":"Text Generation"},
      {"name":"@cf/example/known","context_window":32768,"max_output_tokens":4096}
    ]})";
    if (!ParseModelTokenLimits(2, workers, limits) || limits.size() != 1) return 5;
    if (limits[0].modelId != L"@cf/example/known" ||
        limits[0].inputTokens != 32768 || limits[0].outputTokens != 4096) return 6;

    // Unsupported provider and malformed/empty input must fail closed.
    if (ParseModelTokenLimits(3, gemini, limits)) return 7;
    if (ParseModelTokenLimits(0, "{}", limits)) return 8;
    return 0;
}
