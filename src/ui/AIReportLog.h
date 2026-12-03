#pragma once

#include <windows.h>
#include <climits>
#include <commdlg.h>
#include <string>
#include <vector>

#pragma comment(lib, "Comdlg32.lib")

struct AIReportData
{
    std::wstring feature;
    std::wstring provider;
    std::wstring model;
    std::wstring input;
    std::wstring output;
    std::wstring error;
    std::wstring details;
};

enum class AIReportSaveStatus { Saved, Cancelled, Failed };

inline AIReportSaveStatus SaveAIReportLog(HWND owner, const AIReportData& report)
{
    const std::wstring warning =
        L"不具合報告ログには、メール本文・質問・AIの回答などが含まれる場合があります。\r\n"
        L"個人情報や機密情報が含まれていないか確認してから保存してください。\r\n\r\n"
        L"ログはローカルファイルとして保存され、自動送信されません。\r\n"
        L"保存しますか？";
    if (MessageBoxW(owner, warning.c_str(), L"AI不具合報告の保存確認",
        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return AIReportSaveStatus::Cancelled;

    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t path[32768]{};
    swprintf_s(path, _countof(path),
        L"BeckyAI-Report-%04u%02u%02u-%02u%02u%02u.txt",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    static const wchar_t filter[] =
        L"テキストファイル (*.txt)\0*.txt\0すべてのファイル (*.*)\0*.*\0\0";
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = path;
    dialog.nMaxFile = static_cast<DWORD>(_countof(path));
    dialog.lpstrDefExt = L"txt";
    dialog.lpstrTitle = L"AI不具合報告ログを保存";
    dialog.Flags = OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT |
        OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog))
        return CommDlgExtendedError() == 0
            ? AIReportSaveStatus::Cancelled : AIReportSaveStatus::Failed;

    std::wstring content =
        L"========================================\r\n"
        L"Becky AI Assistant 不具合報告\r\n"
        L"========================================\r\n";
    wchar_t timestamp[64]{};
    swprintf_s(timestamp, _countof(timestamp), L"%04u-%02u-%02u %02u:%02u:%02u",
        now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    content += L"発生日時："; content += timestamp; content += L"\r\n";
    content += L"機能："; content += report.feature; content += L"\r\n";
    content += L"AIサービス："; content += report.provider; content += L"\r\n";
    content += L"モデル："; content += report.model; content += L"\r\n\r\n";
    content += L"[入力・AIに渡した内容]\r\n"; content += report.input; content += L"\r\n\r\n";
    content += L"[AIの回答]\r\n"; content += report.output; content += L"\r\n\r\n";
    content += L"[エラー情報]\r\n"; content += report.error; content += L"\r\n\r\n";
    content += L"[補足情報]\r\n"; content += report.details; content += L"\r\n\r\n";
    content += L"[利用者コメント（必要に応じて追記してください）]\r\n";

    if (content.size() > static_cast<size_t>(INT_MAX))
        return AIReportSaveStatus::Failed;
    const int required = WideCharToMultiByte(CP_UTF8, 0, content.data(),
        static_cast<int>(content.size()), nullptr, 0, nullptr, nullptr);
    if (required <= 0) return AIReportSaveStatus::Failed;
    std::vector<char> bytes;
    bytes.reserve(static_cast<size_t>(required) + 3);
    bytes.push_back(static_cast<char>(0xEF));
    bytes.push_back(static_cast<char>(0xBB));
    bytes.push_back(static_cast<char>(0xBF));
    if (required > 0) {
        const size_t offset = bytes.size();
        bytes.resize(offset + static_cast<size_t>(required));
        if (WideCharToMultiByte(CP_UTF8, 0, content.data(),
            static_cast<int>(content.size()), bytes.data() + offset,
            required, nullptr, nullptr) != required)
            return AIReportSaveStatus::Failed;
    }
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return AIReportSaveStatus::Failed;
    DWORD written = 0;
    const BOOL ok = bytes.size() <= MAXDWORD &&
        WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
        written == bytes.size();
    CloseHandle(file);
    if (!ok) DeleteFileW(path);
    return ok ? AIReportSaveStatus::Saved : AIReportSaveStatus::Failed;
}
