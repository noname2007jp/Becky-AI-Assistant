#pragma once
#include <windows.h>
#include <string>
#include "AIReportLog.h"

INT_PTR ShowResultDialog(HWND owner, HINSTANCE instance, const std::wstring& result,
    const wchar_t* title = L"メール要約", const AIReportData* report = nullptr);
bool ShowReplyDraftDialog(HWND owner, HINSTANCE instance,
    const std::wstring& draft, std::wstring& edited, bool& replyAll,
    const wchar_t* title, const AIReportData* report = nullptr);
