#include "ResultDialog.h"
#include "resource.h"
#include "MarkdownRenderer.h"
#include "providers/WorkersAIReplyFormatting.h"

#include <cstring>
#include <climits>
#include <map>
#include <vector>
#include <utility>

namespace
{
    struct ResultDialogContext {
        const std::wstring* result;
        std::wstring* edited;
        const wchar_t* title;
        bool replyMode;
        bool* replyAll;
        AIReportData report;
        std::map<int, RECT> baseControlRects;
        int baseClientWidth = 0;
        int baseClientHeight = 0;
    };

    void CaptureResultLayout(HWND dialog, ResultDialogContext& context)
    {
        RECT client{};
        GetClientRect(dialog, &client);
        context.baseClientWidth = client.right - client.left;
        context.baseClientHeight = client.bottom - client.top;
        const int ids[] = { IDC_AI_RESULT_TEXT, IDC_AI_COPY_STATUS, IDC_AI_COPY_ALL,
            IDC_AI_INSERT_REPLY, IDC_AI_INSERT_REPLY_ALL, IDC_AI_RESULT_CLOSE, IDC_AI_REPORT };
        for (const int id : ids)
        {
            HWND control = GetDlgItem(dialog, id);
            if (!control) continue;
            RECT rect{};
            GetWindowRect(control, &rect);
            MapWindowPoints(nullptr, dialog, reinterpret_cast<POINT*>(&rect), 2);
            context.baseControlRects.emplace(id, rect);
        }
    }

    void ResizeResultDialog(HWND dialog, ResultDialogContext& context, int width, int height)
    {
        if (context.baseClientWidth <= 0 || context.baseClientHeight <= 0) return;
        const int dx = width - context.baseClientWidth;
        const int dy = height - context.baseClientHeight;
        auto move = [&](int id, bool stretchWidth, bool stretchHeight,
            bool anchorRight, bool anchorBottom)
        {
            const auto found = context.baseControlRects.find(id);
            if (found == context.baseControlRects.end()) return;
            RECT r = found->second;
            if (anchorRight) { r.left += dx; r.right += dx; }
            if (anchorBottom) { r.top += dy; r.bottom += dy; }
            if (stretchWidth) r.right += dx;
            if (stretchHeight) r.bottom += dy;
            MoveWindow(GetDlgItem(dialog, id), r.left, r.top,
                r.right - r.left, r.bottom - r.top, TRUE);
        };
        move(IDC_AI_RESULT_TEXT, true, true, false, false);
        move(IDC_AI_COPY_STATUS, true, false, false, true);
        move(IDC_AI_COPY_ALL, false, false, true, true);
        move(IDC_AI_INSERT_REPLY, false, false, true, true);
        move(IDC_AI_INSERT_REPLY_ALL, false, false, true, true);
        move(IDC_AI_RESULT_CLOSE, false, false, true, true);
        move(IDC_AI_REPORT, false, false, true, true);
    }

    bool CopyToClipboard(HWND owner, const std::wstring& text)
    {
        if (!OpenClipboard(owner)) return false;
        if (!EmptyClipboard()) { CloseClipboard(); return false; }
        const SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!memory) { CloseClipboard(); return false; }
        void* destination = GlobalLock(memory);
        if (!destination) { GlobalFree(memory); CloseClipboard(); return false; }
        std::memcpy(destination, text.c_str(), bytes);
        GlobalUnlock(memory);
        if (!SetClipboardData(CF_UNICODETEXT, memory))
        {
            GlobalFree(memory);
            CloseClipboard();
            return false;
        }
        CloseClipboard();
        return true;
    }

    void SetFormattedResult(HWND edit, const std::wstring& source)
    {
        const MarkdownRenderer::Result rendered = MarkdownRenderer::Render(source);
        SetWindowTextW(edit, rendered.text.c_str());
        SendMessageW(edit, EM_SETSEL, 0, 0);
    }

    INT_PTR CALLBACK ResultDialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_GETMINMAXINFO:
        {
            auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
            if (limits) { limits->ptMinTrackSize.x = 620; limits->ptMinTrackSize.y = 400; }
            return TRUE;
        }
        case WM_SIZE:
        {
            auto* context = reinterpret_cast<ResultDialogContext*>(GetWindowLongPtrW(dialog, DWLP_USER));
            if (context && wParam != SIZE_MINIMIZED)
                ResizeResultDialog(dialog, *context, LOWORD(lParam), HIWORD(lParam));
            return TRUE;
        }
        case WM_INITDIALOG:
        {
            auto* context = reinterpret_cast<ResultDialogContext*>(lParam);
            SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(context));
            if (context) CaptureResultLayout(dialog, *context);
            if (context && context->title) SetWindowTextW(dialog, context->title);
            HWND resultEdit = GetDlgItem(dialog, IDC_AI_RESULT_TEXT);
            SendMessageW(resultEdit, EM_SETLIMITTEXT, 0x7ffffffe, 0);
            if (context && context->result) {
                if (context->replyMode) {
                    // Keep reply drafts readable even when a provider returns the entire
                    // Japanese message as one line. Existing paragraph breaks are preserved.
                    const std::wstring readable = WorkersAIReplyFormatting::EnsureReadableLineBreaks(*context->result);
                    SetWindowTextW(resultEdit, readable.c_str());
                }
                else SetFormattedResult(resultEdit, *context->result);
            }
            if (context && context->replyMode) {
                SendMessageW(resultEdit, EM_SETREADONLY, FALSE, 0);
                SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"返信内容を編集し、確認後に返信画面へ挿入してください。");
                ShowWindow(GetDlgItem(dialog, IDC_AI_INSERT_REPLY), SW_SHOW);
                ShowWindow(GetDlgItem(dialog, IDC_AI_INSERT_REPLY_ALL), SW_SHOW);
            } else {
                SendMessageW(resultEdit, EM_SETREADONLY, TRUE, 0);
                SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"必要な箇所を選択して Ctrl+C でもコピーできます。");
                ShowWindow(GetDlgItem(dialog, IDC_AI_INSERT_REPLY), SW_HIDE);
                ShowWindow(GetDlgItem(dialog, IDC_AI_INSERT_REPLY_ALL), SW_HIDE);
            }
            SendMessageW(resultEdit, EM_SETSEL, 0, 0);
            return TRUE;
        }
        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
            case IDC_AI_REPORT:
            {
                auto* context = reinterpret_cast<ResultDialogContext*>(
                    GetWindowLongPtrW(dialog, DWLP_USER));
                if (!context) return TRUE;
                HWND edit = GetDlgItem(dialog, IDC_AI_RESULT_TEXT);
                const int length = GetWindowTextLengthW(edit);
                std::wstring value(static_cast<size_t>(length) + 1, L'\\0');
                GetWindowTextW(edit, value.data(), length + 1);
                value.resize(static_cast<size_t>(length));
                context->report.output = value;
                const auto status = SaveAIReportLog(dialog, context->report);
                if (status == AIReportSaveStatus::Saved)
                    SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"不具合報告ログを保存しました。");
                else if (status == AIReportSaveStatus::Failed)
                    SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"報告ログを保存できませんでした。");
                return TRUE;
            }
            case IDC_AI_COPY_ALL:
            {
                auto* context = reinterpret_cast<ResultDialogContext*>(
                    GetWindowLongPtrW(dialog, DWLP_USER));
                if (context && context->result) {
                    HWND edit = GetDlgItem(dialog, IDC_AI_RESULT_TEXT);
                    const int length = GetWindowTextLengthW(edit);
                    std::wstring value(static_cast<size_t>(length) + 1, L'\0');
                    GetWindowTextW(edit, value.data(), length + 1);
                    value.resize(static_cast<size_t>(length));
                    if (CopyToClipboard(dialog, value))
                        SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"全文をクリップボードにコピーしました。");
                    else
                        SetDlgItemTextW(dialog, IDC_AI_COPY_STATUS, L"コピーできませんでした。もう一度お試しください。");
                }
                return TRUE;
            }
            case IDC_AI_INSERT_REPLY:
            case IDC_AI_INSERT_REPLY_ALL:
            {
                auto* context = reinterpret_cast<ResultDialogContext*>(GetWindowLongPtrW(dialog, DWLP_USER));
                if (!context || !context->replyMode || !context->edited) return TRUE;
                HWND edit = GetDlgItem(dialog, IDC_AI_RESULT_TEXT);
                const int length = GetWindowTextLengthW(edit);
                std::wstring value(static_cast<size_t>(length) + 1, L'\0');
                GetWindowTextW(edit, value.data(), length + 1);
                value.resize(static_cast<size_t>(length));
                if (value.empty()) {
                    MessageBoxW(dialog, L"返信文が空です。", L"Becky AI Assistant", MB_OK | MB_ICONWARNING);
                    return TRUE;
                }
                *context->edited = std::move(value);
                if (context->replyAll) *context->replyAll = (LOWORD(wParam) == IDC_AI_INSERT_REPLY_ALL);
                EndDialog(dialog, LOWORD(wParam));
                return TRUE;
            }
            case IDC_AI_RESULT_CLOSE:
            case IDCANCEL:
            case IDOK:
                EndDialog(dialog, LOWORD(wParam));
                return TRUE;
            default: break;
            }
            break;
        case WM_CLOSE:
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        default: break;
        }
        return FALSE;
    }
}

INT_PTR ShowResultDialog(HWND owner, HINSTANCE instance, const std::wstring& result, const wchar_t* title, const AIReportData* report)
{
    ResultDialogContext context{ &result, nullptr, title, false, nullptr, report ? *report : AIReportData{} };
    return DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_AI_RESULT),
        owner, ResultDialogProc, reinterpret_cast<LPARAM>(&context));
}

bool ShowReplyDraftDialog(HWND owner, HINSTANCE instance, const std::wstring& draft, std::wstring& edited, bool& replyAll, const wchar_t* title, const AIReportData* report)
{
    replyAll = false;
    ResultDialogContext context{ &draft, &edited, title ? title : L"返信文案", true, &replyAll, report ? *report : AIReportData{} };
    const INT_PTR result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_AI_RESULT), owner,
        ResultDialogProc, reinterpret_cast<LPARAM>(&context));
    return result == IDC_AI_INSERT_REPLY || result == IDC_AI_INSERT_REPLY_ALL;
}
