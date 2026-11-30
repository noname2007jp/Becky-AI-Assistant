#include "ModelTokenLimits.h"

#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

namespace {
std::wstring Path(int provider, bool create)
{
    if (provider < 0 || provider > 2) return {};
    wchar_t appData[MAX_PATH] = {};
    if (SHGetFolderPathW(nullptr, CSIDL_APPDATA | (create ? CSIDL_FLAG_CREATE : 0),
        nullptr, SHGFP_TYPE_CURRENT, appData) != S_OK) return {};
    const std::wstring dir = std::wstring(appData) + L"\\Becky-AI-Assistant";
    if (create && !CreateDirectoryW(dir.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS) return {};
    return dir + (provider == 0 ? L"\\gemini-token-limits.tsv" :
        provider == 1 ? L"\\groq-token-limits.tsv" : L"\\workers-ai-token-limits.tsv");
}
bool Utf8(const std::wstring& in, std::string& out)
{
    if (in.empty()) { out.clear(); return true; }
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in.data(),
        static_cast<int>(in.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return false;
    out.resize(static_cast<size_t>(n));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in.data(),
        static_cast<int>(in.size()), out.data(), n, nullptr, nullptr) == n;
}
bool Wide(const std::string& in, std::wstring& out)
{
    if (in.empty()) { out.clear(); return true; }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(),
        static_cast<int>(in.size()), nullptr, 0);
    if (n <= 0) return false;
    out.resize(static_cast<size_t>(n));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(),
        static_cast<int>(in.size()), out.data(), n) == n;
}
bool ReadString(const std::string& s, size_t& p, std::string& out)
{
    if (p >= s.size() || s[p++] != '"') return false;
    out.clear();
    while (p < s.size()) {
        char c = s[p++];
        if (c == '"') return true;
        if (c == '\\') {
            if (p >= s.size()) return false;
            char e = s[p++];
            if (e == '"' || e == '\\' || e == '/') out += e;
            else return false;
        } else if (static_cast<unsigned char>(c) < 0x20) return false;
        else out += c;
    }
    return false;
}
bool NumberField(const std::string& obj, const char* key, uint64_t& value)
{
    const std::string k = std::string("\"") + key + "\"";
    size_t p = obj.find(k);
    if (p == std::string::npos) return false;
    p = obj.find(':', p + k.size());
    if (p == std::string::npos) return false;
    ++p;
    while (p < obj.size() && (obj[p] == ' ' || obj[p] == '\t' ||
        obj[p] == '\r' || obj[p] == '\n')) ++p;
    if (p >= obj.size() || obj[p] < '0' || obj[p] > '9') return false;
    uint64_t n = 0;
    while (p < obj.size() && obj[p] >= '0' && obj[p] <= '9') {
        const unsigned digit = static_cast<unsigned>(obj[p++] - '0');
        if (n > (UINT64_MAX - digit) / 10) return false;
        n = n * 10 + digit;
    }
    value = n;
    return true;
}
std::string StringField(const std::string& obj, const char* key)
{
    const std::string k = std::string("\"") + key + "\"";
    size_t p = obj.find(k);
    if (p == std::string::npos) return {};
    p = obj.find(':', p + k.size());
    if (p == std::string::npos) return {};
    ++p;
    while (p < obj.size() && (obj[p] == ' ' || obj[p] == '\t' ||
        obj[p] == '\r' || obj[p] == '\n')) ++p;
    std::string value;
    return ReadString(obj, p, value) ? value : std::string{};
}
std::vector<std::string> Objects(const std::string& json, const char* arrayName)
{
    std::vector<std::string> out;
    const std::string key = std::string("\"") + arrayName + "\"";
    size_t p = json.find(key);
    if (p == std::string::npos || (p = json.find('[', p + key.size())) == std::string::npos) return out;
    ++p;
    while (p < json.size()) {
        while (p < json.size() && (json[p] == ' ' || json[p] == '\r' ||
            json[p] == '\n' || json[p] == '\t' || json[p] == ',')) ++p;
        if (p >= json.size() || json[p] == ']') break;
        if (json[p] != '{') { ++p; continue; }
        const size_t begin = p;
        int depth = 0; bool quoted = false, escaped = false;
        for (; p < json.size(); ++p) {
            const char c = json[p];
            if (quoted) {
                if (!escaped && c == '"') quoted = false;
                if (!escaped && c == '\\') escaped = true; else escaped = false;
                continue;
            }
            if (c == '"') quoted = true;
            else if (c == '{') ++depth;
            else if (c == '}' && --depth == 0) { ++p; break; }
        }
        if (depth != 0) break;
        out.push_back(json.substr(begin, p - begin));
    }
    return out;
}
}

bool ParseModelTokenLimits(int provider, const std::string& json,
    std::vector<ModelTokenLimits>& limits)
{
    limits.clear();
    if (provider < 0 || provider > 2 || json.empty() || json.size() > 4 * 1024 * 1024) return false;
    const char* array = provider == 0 ? "models" : provider == 1 ? "data" : "result";
    for (const auto& obj : Objects(json, array)) {
        std::string id = provider == 0 ? StringField(obj, "name") :
            StringField(obj, provider == 1 ? "id" : "name");
        if (id.rfind("models/", 0) == 0) id.erase(0, 7);
        if (id.empty()) continue;
        ModelTokenLimits item;
        item.provider = provider;
        if (!Wide(id, item.modelId)) continue;
        if (provider == 0) {
            NumberField(obj, "inputTokenLimit", item.inputTokens);
            NumberField(obj, "outputTokenLimit", item.outputTokens);
            item.source = L"Gemini model catalog";
        } else if (provider == 1) {
            NumberField(obj, "context_window", item.inputTokens);
            NumberField(obj, "max_completion_tokens", item.outputTokens);
            item.source = L"Groq model catalog";
        } else {
            // Workers AI catalog responses do not consistently expose token limits.
            // Accept explicit fields only; absent metadata remains unknown.
            NumberField(obj, "context_window", item.inputTokens);
            NumberField(obj, "max_output_tokens", item.outputTokens);
            item.source = L"Workers AI model catalog";
        }
        if (item.inputTokens || item.outputTokens) limits.push_back(std::move(item));
    }
    return !limits.empty();
}

bool SaveModelTokenLimits(int provider, const std::vector<ModelTokenLimits>& limits,
    std::wstring& error)
{
    error.clear();
    if (provider < 0 || provider > 2 || limits.size() > 2000) {
        error = L"モデル上限情報の保存内容が正しくありません。"; return false;
    }
    const std::wstring path = Path(provider, true);
    if (path.empty()) { error = L"モデル上限情報の保存先を取得できません。"; return false; }
    const std::wstring temp = path + L".tmp";
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) { error = L"モデル上限情報ファイルを作成できません。"; return false; }
    file << "BAIML1\n";
    for (const auto& item : limits) {
        if (item.provider != provider || item.modelId.empty() ||
            item.modelId.find_first_of(L"\r\n\t") != std::wstring::npos) continue;
        std::string id;
        if (!Utf8(item.modelId, id)) continue;
        file << id << '\t' << item.inputTokens << '\t' << item.outputTokens << '\n';
    }
    file.close();
    if (!file || !MoveFileExW(temp.c_str(), path.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str()); error = L"モデル上限情報を保存できません。"; return false;
    }
    return true;
}

bool LoadModelTokenLimits(int provider, std::vector<ModelTokenLimits>& limits,
    std::wstring& error)
{
    limits.clear(); error.clear();
    const std::wstring path = Path(provider, false);
    if (path.empty()) { error = L"モデル上限情報の保存先を取得できません。"; return false; }
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::string bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (bytes.size() > 1024 * 1024 || bytes.rfind("BAIML1\n", 0) != 0) {
        error = L"保存済みモデル上限情報の形式が正しくありません。"; return false;
    }
    size_t pos = 7;
    while (pos < bytes.size()) {
        size_t end = bytes.find('\n', pos); if (end == std::string::npos) end = bytes.size();
        const std::string line = bytes.substr(pos, end - pos);
        const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
        if (a != std::string::npos && b != std::string::npos) {
            ModelTokenLimits item; item.provider = provider;
            if (Wide(line.substr(0, a), item.modelId)) {
                try {
                    item.inputTokens = std::stoull(line.substr(a + 1, b - a - 1));
                    item.outputTokens = std::stoull(line.substr(b + 1));
                    limits.push_back(std::move(item));
                } catch (...) {}
            }
        }
        pos = end + 1;
        if (limits.size() > 2000) { limits.clear(); error = L"保存済みモデル上限情報の件数が多すぎます。"; return false; }
    }
    return !limits.empty();
}

bool FindModelTokenLimits(int provider, const std::wstring& modelId,
    ModelTokenLimits& limits, std::wstring& error)
{
    std::vector<ModelTokenLimits> all;
    if (!LoadModelTokenLimits(provider, all, error)) return false;
    const auto it = std::find_if(all.begin(), all.end(), [&](const ModelTokenLimits& item) {
        return item.modelId == modelId;
    });
    if (it == all.end()) return false;
    limits = *it;
    return true;
}
