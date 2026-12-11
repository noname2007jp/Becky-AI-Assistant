#include "ProofreadDialog.h"
#include "settings/PromptCustomization.h"
#include "resource.h"
#include "ProgressIndicator.h"
#include "PiiMaskPreviewDialog.h"
#include "gemini/GeminiProofread.h"
#include "mail/MailSignatureStripper.h"
#include "gemini/GeminiAsync.h"
#include "gemini/GeminiModels.h"
#include "gemini/GeminiFallback.h"
#include "gemini/PiiMasker.h"
#include "settings/AIProviderSettings.h"
#include "providers/GroqClient.h"
#include "providers/WorkersAIClient.h"
#include "providers/ProviderModelCatalogStore.h"
#include "providers/ProviderModelEligibility.h"
#include "providers/ProviderModelFallback.h"
#include "providers/CrossProviderFallback.h"
#include "AIReportLog.h"
#include <commctrl.h>
#include <algorithm>
#include <string>
#include <vector>

namespace {
struct Context {
    HWND compose = nullptr; HINSTANCE instance = nullptr; CBeckyAPI* api = nullptr;
    std::wstring original;
    std::vector<GeminiModelOption> models;
    std::vector<std::wstring> providerModels;
    AIProviderSettings providerSettings;
    AIReportData lastReport;
    bool settingsLoaded = false;
    bool busy = false; bool closeAfterCancel = false; GeminiAsync::WorkItem* work = nullptr;
};
std::wstring GetText(HWND dlg, int id) {
    HWND h = GetDlgItem(dlg,id); int n=GetWindowTextLengthW(h);
    std::wstring s((size_t)n+1,L'\0'); GetWindowTextW(h,s.data(),n+1); s.resize((size_t)n); return s;
}
std::wstring NormalizeWindowsNewlines(const std::wstring& value) {
    std::wstring out;
    out.reserve(value.size() + 16);
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == L'\r') {
            out += L"\r\n";
            if (i + 1 < value.size() && value[i + 1] == L'\n') ++i;
        } else if (value[i] == L'\n') {
            out += L"\r\n";
        } else {
            out += value[i];
        }
    }
    return out;
}
std::wstring FromAnsi(const char* s) {
    if(!s||!*s)return {};
    int n=MultiByteToWideChar(CP_ACP,0,s,-1,nullptr,0); if(n<=1)return {};
    std::wstring w((size_t)n,L'\0'); MultiByteToWideChar(CP_ACP,0,s,-1,w.data(),n); w.resize((size_t)n-1); return w;
}
std::string ToAnsi(const std::wstring& s) {
    if(s.empty())return {};
    int n=WideCharToMultiByte(CP_ACP,0,s.c_str(),-1,nullptr,0,nullptr,nullptr); if(n<=1)return {};
    std::string a((size_t)n,'\0'); WideCharToMultiByte(CP_ACP,0,s.c_str(),-1,a.data(),n,nullptr,nullptr); a.resize((size_t)n-1); return a;
}
void UpdateProofreadLevelDisplay(HWND d) {
    static const wchar_t* labels[] = {
        L"誤字・文法のみ", L"最小限", L"控えめ", L"自然に整える", L"標準",
        L"丁寧に整える", L"柔らかく", L"明瞭に改善", L"積極的に改善", L"洗練"
    };
    int level = static_cast<int>(SendDlgItemMessageW(d, IDC_PROOFREAD_LEVEL, TBM_GETPOS, 0, 0));
    if (level < 1) level = 1;
    if (level > 10) level = 10;
    wchar_t text[128] = {};
    wsprintfW(text, L"%d/10  %s", level, labels[level - 1]);
    SetDlgItemTextW(d, IDC_PROOFREAD_LEVEL_LABEL, text);
}
void InitializeProofreadLevel(HWND d) {
    HWND slider = GetDlgItem(d, IDC_PROOFREAD_LEVEL);
    SendMessageW(slider, TBM_SETRANGE, TRUE, MAKELONG(1, 10));
    SendMessageW(slider, TBM_SETTICFREQ, 1, 0);
    SendMessageW(slider, TBM_SETPOS, TRUE, 5);
    UpdateProofreadLevelDisplay(d);
}
void SetBusy(HWND d, bool busy) {
    EnableWindow(GetDlgItem(d,IDC_PROOFREAD_RUN),!busy);
    EnableWindow(GetDlgItem(d,IDC_PROOFREAD_MODEL),!busy);
    EnableWindow(GetDlgItem(d,IDC_PROOFREAD_MASK),!busy);
    EnableWindow(GetDlgItem(d,IDC_PROOFREAD_LEVEL),!busy);
    EnableWindow(GetDlgItem(d,IDC_PROOFREAD_APPLY),!busy);
    ShowWindow(GetDlgItem(d,IDC_PROOFREAD_CANCEL_REQUEST),busy?SW_SHOW:SW_HIDE);
}

const wchar_t* ProofreadProviderName(AIProvider provider) {
    switch (provider) {
    case AIProvider::Groq: return L"Groq";
    case AIProvider::WorkersAI: return L"Cloudflare Workers AI";
    case AIProvider::Gemini: default: return L"Gemini";
    }
}

void ClearProviderSecrets(AIProviderSettings& settings) {
    for (auto* value : { &settings.geminiApiKey, &settings.groqApiKey, &settings.workersApiToken }) {
        if (!value->empty()) SecureZeroMemory(value->data(), value->size() * sizeof(wchar_t));
        value->clear();
    }
}

void InitializeProofreadModels(HWND dialog, Context* context) {
    if (!context || !context->settingsLoaded) return;
    SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_RESETCONTENT, 0, 0);
    const auto provider = context->providerSettings.provider;
    int selected = -1;
    if (provider == AIProvider::Gemini) {
        std::wstring error;
        if (!LoadGeminiModelCatalog(context->models, error) || context->models.empty())
            context->models = DefaultGeminiModels();
        std::wstring preferred = context->providerSettings.geminiModel;
        if (preferred.empty()) {
            GeminiReliabilityOptions reliability;
            std::wstring settingsError;
            if (LoadGeminiReliabilityOptions(reliability, settingsError))
                preferred = reliability.defaultModel;
        }
        for (size_t i = 0; i < context->models.size(); ++i) {
            SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(context->models[i].label.c_str()));
            if (context->models[i].id == preferred) selected = static_cast<int>(i);
        }
    } else {
        const int providerId = provider == AIProvider::Groq ? 1 : 2;
        const std::wstring preferred = provider == AIProvider::Groq
            ? context->providerSettings.groqModel : context->providerSettings.workersModel;
        std::wstring error;
        if (!LoadProviderModelCatalog(providerId, context->providerModels, error))
            context->providerModels.clear();
        context->providerModels.erase(
            std::remove_if(context->providerModels.begin(), context->providerModels.end(),
                [providerId](const std::wstring& id) {
                    return providerId == 1
                        ? !provider_model_eligibility::IsGroqChatCompletionModelEligible(id)
                        : !provider_model_eligibility::IsWorkersAIChatCompletionModelEligible(id);
                }), context->providerModels.end());
        const bool preferredEligible = providerId == 1
            ? provider_model_eligibility::IsGroqChatCompletionModelEligible(preferred)
            : provider_model_eligibility::IsWorkersAIChatCompletionModelEligible(preferred);
        if (!preferred.empty() && preferredEligible &&
            std::find(context->providerModels.begin(), context->providerModels.end(), preferred) ==
                context->providerModels.end())
            context->providerModels.insert(context->providerModels.begin(), preferred);
        for (size_t i = 0; i < context->providerModels.size(); ++i) {
            SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(context->providerModels[i].c_str()));
            if (context->providerModels[i] == preferred) selected = static_cast<int>(i);
        }
    }
    if (selected < 0 && SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_GETCOUNT, 0, 0) > 0)
        selected = 0;
    SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_SETCURSEL, selected, 0);
}

std::wstring SelectedProofreadModel(HWND dialog, Context* context) {
    if (!context) return {};
    const LRESULT index = SendDlgItemMessageW(dialog, IDC_PROOFREAD_MODEL, CB_GETCURSEL, 0, 0);
    if (index < 0) return {};
    if (context->providerSettings.provider == AIProvider::Gemini) {
        if (static_cast<size_t>(index) >= context->models.size()) return {};
        return context->models[static_cast<size_t>(index)].id;
    }
    if (static_cast<size_t>(index) >= context->providerModels.size()) return {};
    return context->providerModels[static_cast<size_t>(index)];
}

bool PersistSelectedProofreadModel(HWND dialog, Context* context, std::wstring& error) {
    const std::wstring model = SelectedProofreadModel(dialog, context);
    if (model.empty()) { error = L"校正モデルを選択してください。"; return false; }
    switch (context->providerSettings.provider) {
    case AIProvider::Gemini: context->providerSettings.geminiModel = model; break;
    case AIProvider::Groq: context->providerSettings.groqModel = model; break;
    case AIProvider::WorkersAI: context->providerSettings.workersModel = model; break;
    }
    return SaveAIProviderSettings(context->providerSettings, error);
}

GeminiGenerateResult GenerateProofreadForProvider(
    AIProvider provider, const AIProviderSettings& settings, const std::wstring& model,
    const std::wstring& body, int level, PiiMasker* masker,
    const std::atomic<int>* cancelState) {
    if (model.empty()) {
        GeminiGenerateResult missing{ false, 0, {}, L"校正モデルが選択されていません。設定画面でモデルを確認してください。" };
        return missing;
    }
    if (body.empty() || body.size() > 50000) {
        GeminiGenerateResult invalid{ false, 0, {}, body.empty()
            ? L"校正するメール本文がありません。"
            : L"本文が長すぎます（50,000文字以内）。" };
        return invalid;
    }
    if (provider == AIProvider::Gemini) {
        if (settings.geminiApiKey.empty()) {
            GeminiGenerateResult missing{ false, 0, {}, L"Gemini APIキーが設定されていません。設定画面を確認してください。" };
            return missing;
        }
        GeminiReliabilityOptions reliability;
        std::wstring error;
        const bool fallback = LoadGeminiReliabilityOptions(reliability, error) &&
            reliability.automaticModelFallback;
        std::vector<GeminiModelOption> models;
        if (!LoadGeminiModelCatalog(models, error) || models.empty())
            models = DefaultGeminiModels();
        std::wstring thinking;
        for (const auto& item : models) if (item.id == model) { thinking = item.thinking; break; }
        return GenerateWithModelFallback(model, thinking, models, fallback,
            [&](const std::wstring& id, const std::wstring& thinkingLevel) {
                return GenerateEmailProofread(settings.geminiApiKey, id, thinkingLevel,
                    body, level, masker);
            }, cancelState);
    }

    GeminiGenerateResult result{ false, 0, {}, L"" };
    const std::wstring bodyWithoutSignature = MailSignature::RemoveObviousSignature(body);
    const std::wstring preservedSignature = body.substr(bodyWithoutSignature.size());
    if (bodyWithoutSignature.empty()) {
        result.error = L"校正対象の本文がありません（署名以外の本文を確認してください）。";
        return result;
    }
    if (!masker || !masker->IsReady()) {
        result.error = masker ? masker->Error() : L"マスキング設定を初期化できません。";
        return result;
    }
    const std::wstring prompt = masker->Mask(bodyWithoutSignature);
    std::wstring systemPrompt = BuildEmailProofreadInstruction(level);
    systemPrompt = prompt_customization::AppendInstruction(systemPrompt, prompt_customization::Feature::Proofread, &settings);
    systemPrompt = masker->Mask(systemPrompt);
    if (masker->IsEnabled() && masker->ReplacementCount() > 0) {
        systemPrompt +=
            L"\n\n【最重要：マスキング文字列の保持】"
            L"角括弧で囲まれた保護プレースホルダー（例：[EMAIL_1]、[PERSON_1]、[MANUAL_1]）を"
            L"一字一句変更せず、削除・翻訳・分割・結合・重複せず、同じ文脈と順序で必ず残してください。";
    }
    const auto validate = [&](GeminiGenerateResult response) {
        if (response.success && !masker->ContainsAllTokens(response.text)) {
            response.success = false;
            response.text.clear();
            response.error = L"マスキングした情報の一部が校正結果から欠落しました。結果は適用できません。";
            response.retryable = true;
        }
        if (response.success) {
            response.text = masker->Restore(response.text);
            response.text += preservedSignature;
        }
        return response;
    };
    if (provider == AIProvider::Groq) {
        if (settings.groqApiKey.empty()) { result.error = L"Groq APIキーが設定されていません。設定画面を確認してください。"; return result; }
        return validate(GenerateWithProviderModelFallback(1, model, cancelState, {},
            [&](const std::wstring& candidate) {
                return GenerateGroqChatCompletion(settings.groqApiKey, candidate,
                    systemPrompt, prompt, 8192, cancelState, {}, &settings);
            }));
    }
    if (settings.workersAccountId.empty() || settings.workersApiToken.empty()) {
        result.error = L"Cloudflare Account IDまたはWorkers AI APIトークンが設定されていません。";
        return result;
    }
    return validate(GenerateWithProviderModelFallback(2, model, cancelState, {},
        [&](const std::wstring& candidate) {
            return GenerateWorkersAIChatCompletion(settings.workersApiToken,
                settings.workersAccountId, candidate, systemPrompt, prompt, 8192,
                cancelState, {}, &settings);
        }));
}

GeminiGenerateResult GenerateProofreadWithConfiguredProvider(
    AIProviderSettings& settings, const std::wstring& body, int level,
    PiiMasker masker, const std::atomic<int>* cancelState, HWND owner) {
    auto generate = [&](AIProvider provider) {
        const std::wstring model = provider == AIProvider::Gemini ? settings.geminiModel :
            (provider == AIProvider::Groq ? settings.groqModel : settings.workersModel);
        return GenerateProofreadForProvider(provider, settings, model, body, level, &masker, cancelState);
    };
    auto confirm = [owner](AIProvider from, AIProvider to, const std::wstring& reason) {
        const std::wstring message =
            L"現在のAIサービス「" + std::wstring(ProofreadProviderName(from)) +
            L"」で" + reason + L"が発生しました。\r\n\r\n「" +
            ProofreadProviderName(to) + L"」へ切り替えて校正を続けますか？\r\n\r\n" +
            L"校正対象の本文が切り替え先のサービスへ送信されます。";
        return MessageBoxW(owner, message.c_str(), L"AIサービス切り替え確認",
            MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) == IDYES;
    };
    return cross_provider_fallback::GenerateWithCrossProviderFallback(
        settings.provider, settings, generate, confirm, cancelState);
}

INT_PTR CALLBACK Proc(HWND d, UINT m, WPARAM w, LPARAM l) {
    if(m==WM_INITDIALOG) {
        auto* c=reinterpret_cast<Context*>(l); SetWindowLongPtrW(d,DWLP_USER,(LONG_PTR)c);
        char mime[256]{}; LPSTR body=c->api->CompGetText(c->compose,mime,sizeof(mime));
        if(body){c->original=NormalizeWindowsNewlines(FromAnsi(body));c->api->Free(body);}
        if(c->original.empty()) {
            MessageBoxW(d,L"校正する本文がありません。メール本文を入力してから実行してください。",L"メール校正",MB_OK|MB_ICONINFORMATION);
            EndDialog(d,IDCANCEL); return TRUE;
        }
        SendDlgItemMessageW(d,IDC_PROOFREAD_ORIGINAL,EM_SETLIMITTEXT,100000,0);
        SendDlgItemMessageW(d,IDC_PROOFREAD_RESULT,EM_SETLIMITTEXT,100000,0);
        SetDlgItemTextW(d,IDC_PROOFREAD_ORIGINAL,c->original.c_str());
        InitializeProofreadLevel(d);
        std::wstring settingsError;
        c->settingsLoaded = LoadAIProviderSettings(c->providerSettings, settingsError);
        if (!c->settingsLoaded) {
            SetDlgItemTextW(d, IDC_PROOFREAD_STATUS,
                settingsError.empty() ? L"AIサービス設定を読み込めません。" : settingsError.c_str());
            MessageBoxW(d, settingsError.c_str(), L"AIサービス設定エラー", MB_OK | MB_ICONWARNING);
            EndDialog(d, IDCANCEL); return TRUE;
        }
        InitializeProofreadModels(d, c);
        SetDlgItemTextW(d, IDC_PROOFREAD_MODEL_LABEL,
            (std::wstring(ProofreadProviderName(c->providerSettings.provider)) + L"モデル").c_str());
        SetDlgItemTextW(d, IDC_PROOFREAD_STATUS,
            (std::wstring(ProofreadProviderName(c->providerSettings.provider)) +
             L"を使用します。本文を確認し「校正する」を押してください。").c_str());
        PiiMaskOptions maskOptions; std::wstring maskError;
        if (LoadPiiMaskOptions(maskOptions, maskError) && maskOptions.enabled)
            CheckDlgButton(d, IDC_PROOFREAD_MASK, BST_CHECKED);
        else
            CheckDlgButton(d, IDC_PROOFREAD_MASK, BST_UNCHECKED);
        ShowWindow(GetDlgItem(d,IDC_PROOFREAD_CANCEL_REQUEST),SW_HIDE);
        return TRUE;
    }
    if(m==GeminiAsync::WM_GENERATION_COMPLETE) {
        auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));
        auto* work=reinterpret_cast<GeminiAsync::WorkItem*>(l); if(!work)return TRUE;
        if(c){
            c->busy=false;c->work=nullptr;SetBusy(d,false);
            const auto& r=work->result;
            if (!r.cancelled) {
                if (!r.providerUsed.empty()) c->lastReport.provider = r.providerUsed;
                if (!r.modelUsed.empty()) c->lastReport.model = r.modelUsed;
                c->lastReport.output = r.text;
                c->lastReport.error = r.success ? L"" : r.error;
                c->lastReport.details += L"\r\n";
                c->lastReport.details += r.notice;
            }
            if(r.cancelled){
                SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"校正をキャンセルしました。");
                bool close=c->closeAfterCancel;c->closeAfterCancel=false;
                GeminiAsync::Destroy(work);if(close)EndDialog(d,IDCANCEL);return TRUE;
            }
            c->closeAfterCancel=false;
            if(!r.success){
                SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"校正に失敗しました。");
                MessageBoxW(d,r.error.c_str(),(std::wstring(r.providerUsed.empty() ? ProofreadProviderName(c->providerSettings.provider) : r.providerUsed) + L" APIエラー").c_str(),MB_OK|MB_ICONWARNING);
            } else {
                const std::wstring displayResult=NormalizeWindowsNewlines(r.text);
                SetDlgItemTextW(d,IDC_PROOFREAD_RESULT,displayResult.c_str());
                SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,r.notice.empty()?L"校正結果を確認してください。":r.notice.c_str());
            }
        }
        GeminiAsync::Destroy(work);return TRUE;
    }
    if(m==WM_HSCROLL) {
        if (reinterpret_cast<HWND>(l) == GetDlgItem(d, IDC_PROOFREAD_LEVEL))
            UpdateProofreadLevelDisplay(d);
        return reinterpret_cast<HWND>(l) == GetDlgItem(d, IDC_PROOFREAD_LEVEL);
    }
    if(m==WM_COMMAND) {
        switch(LOWORD(w)){
        case IDC_PROOFREAD_RUN:{
            auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));if(!c||c->busy)return TRUE;
            const std::wstring selectedModel = SelectedProofreadModel(d, c);
            if (selectedModel.empty()) {
                MessageBoxW(d, L"設定中のAIサービスで利用できる校正モデルがありません。設定画面でモデル一覧を更新してください。",
                    L"校正モデル", MB_OK | MB_ICONWARNING); return TRUE;
            }
            std::wstring error;
            if (!PersistSelectedProofreadModel(d, c, error)) {
                MessageBoxW(d, error.c_str(), L"AIサービス設定エラー", MB_OK | MB_ICONWARNING); return TRUE;
            }
            PiiMasker masker;if(!masker.IsReady()){MessageBoxW(d,masker.Error().c_str(),L"マスキング設定エラー",MB_OK|MB_ICONWARNING);return TRUE;}
            masker.SetEnabled(IsDlgButtonChecked(d, IDC_PROOFREAD_MASK) == BST_CHECKED);
            // Every proofreading pass starts from the proofreading target, never the previous result.
            // Keep the target unchanged so the user can compare levels against the same source.
            std::wstring source = GetText(d, IDC_PROOFREAD_ORIGINAL);
            if (source.empty()) source = c->original;
            source = NormalizeWindowsNewlines(source);
            const std::wstring sendableSource = MailSignature::RemoveObviousSignature(source);
            const std::wstring masked = masker.Mask(sendableSource);
            if(masker.IsEnabled()&&!ShowPiiMaskPreviewDialog(d,c->instance,
                (std::wstring(L"メール校正：") + ProofreadProviderName(c->providerSettings.provider) + L"へ送信する内容の確認").c_str(),
                masked,masker))return TRUE;
            const int proofreadLevel = static_cast<int>(SendDlgItemMessageW(d, IDC_PROOFREAD_LEVEL, TBM_GETPOS, 0, 0));
            c->lastReport = AIReportData{};
            c->lastReport.feature = L"メール校正";
            c->lastReport.provider = ProofreadProviderName(c->providerSettings.provider);
            c->lastReport.model = selectedModel;
            c->lastReport.input = source;
            c->lastReport.details = L"校正レベル：" + std::to_wstring(proofreadLevel) + L"/10\r\nマスキング：" +
                (masker.IsEnabled() ? L"有効" : L"無効");
            AIProviderSettings workerSettings = c->providerSettings;
            const AIProvider selectedProvider = workerSettings.provider;
            c->busy=true;SetBusy(d,true);
            ShowApiProcessingStatus(d,IDC_PROOFREAD_STATUS,
                (std::wstring(ProofreadProviderName(selectedProvider)) + L"でメール本文を校正しています...").c_str());
            bool started=GeminiAsync::Start(d, std::wstring{},
                [workerSettings = std::move(workerSettings), source, masker, proofreadLevel, d]
                (const std::wstring&, const std::atomic<int>& cancel) mutable {
                    try {
                        GeminiGenerateResult result = GenerateProofreadWithConfiguredProvider(
                            workerSettings, source, proofreadLevel, masker, &cancel, d);
                        ClearProviderSecrets(workerSettings);
                        return result;
                    } catch (...) {
                        ClearProviderSecrets(workerSettings);
                        throw;
                    }
                },0,&c->work);
            if(!started){c->busy=false;c->work=nullptr;SetBusy(d,false);SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"バックグラウンド処理を開始できませんでした。");}
            return TRUE;
        }
        case IDC_PROOFREAD_REPORT:{
            auto* c = reinterpret_cast<Context*>(GetWindowLongPtrW(d, DWLP_USER));
            if (!c || (c->lastReport.input.empty() && c->lastReport.output.empty() &&
                c->lastReport.error.empty())) {
                MessageBoxW(d, L"報告できる校正処理がありません。先に校正を実行してください。",
                    L"AI不具合報告", MB_OK | MB_ICONINFORMATION);
                return TRUE;
            }
            const auto status = SaveAIReportLog(d, c->lastReport);
            if (status == AIReportSaveStatus::Saved)
                SetDlgItemTextW(d, IDC_PROOFREAD_STATUS, L"不具合報告ログを保存しました。");
            else if (status == AIReportSaveStatus::Failed)
                SetDlgItemTextW(d, IDC_PROOFREAD_STATUS, L"報告ログを保存できませんでした。");
            return TRUE;
        }
        case IDC_PROOFREAD_MODEL:
            if (HIWORD(w) == CBN_SELCHANGE) return TRUE;
            break;
        case IDC_PROOFREAD_CANCEL_REQUEST:{
            auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));
            if(c&&c->busy&&c->work){EnableWindow(GetDlgItem(d,IDC_PROOFREAD_CANCEL_REQUEST),FALSE);SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"キャンセルしています...");GeminiAsync::RequestCancel(c->work);}return TRUE;
        }
        case IDC_PROOFREAD_APPLY:{
            auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));if(!c)return TRUE;
            const std::wstring corrected=GetText(d,IDC_PROOFREAD_RESULT);
            if(corrected.empty()){MessageBoxW(d,L"校正結果がありません。先に校正を実行してください。",L"メール校正",MB_OK|MB_ICONINFORMATION);return TRUE;}
            if(MessageBoxW(d,L"校正結果で現在のメール本文を置き換えます。\n\n元の本文は自動保存されません。適用しますか？",L"校正結果の適用確認",MB_YESNO|MB_ICONWARNING|MB_DEFBUTTON2)!=IDYES)return TRUE;
            const std::wstring normalized=NormalizeWindowsNewlines(corrected);
            const std::string a=ToAnsi(normalized);
            if(a.empty()){MessageBoxW(d,L"校正結果をBecky!の文字コードに変換できませんでした。",L"メール校正",MB_OK|MB_ICONWARNING);return TRUE;}
            c->api->CompSetText(c->compose,0,a.c_str());EndDialog(d,IDOK);return TRUE;
        }
        case IDCANCEL:
        case IDC_PROOFREAD_CLOSE:{
            auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));
            if(c&&c->busy){c->closeAfterCancel=true;if(c->work)GeminiAsync::RequestCancel(c->work);SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"キャンセルして終了しています...");return TRUE;}
            EndDialog(d,IDCANCEL);return TRUE;
        }
        }
    }
    if(m==WM_CLOSE){auto* c=reinterpret_cast<Context*>(GetWindowLongPtrW(d,DWLP_USER));
        if(c&&c->busy){c->closeAfterCancel=true;if(c->work)GeminiAsync::RequestCancel(c->work);SetDlgItemTextW(d,IDC_PROOFREAD_STATUS,L"キャンセルして終了しています...");return TRUE;}
        EndDialog(d,IDCANCEL);return TRUE;}
    return FALSE;
}
}
INT_PTR ShowEmailProofreadDialog(HWND composeWindow,HINSTANCE instance,CBeckyAPI& api){
    Context c;c.compose=composeWindow;c.instance=instance;c.api=&api;
    const INT_PTR result = DialogBoxParamW(instance,MAKEINTRESOURCEW(IDD_EMAIL_PROOFREAD),
        composeWindow,Proc,(LPARAM)&c);
    ClearProviderSecrets(c.providerSettings);
    return result;
}
