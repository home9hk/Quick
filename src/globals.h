#pragma once
#include <windows.h>

// GUID 發佈後不可更改：使用者的鍵盤清單靠它們認出本輸入法。
const GUID CLSID_QuickTip = {0x68229ee9, 0x0f3b, 0x4c2b, {0xb2, 0x94, 0x7b, 0xed, 0x23, 0x4d, 0x22, 0x8d}};
const GUID GUID_QuickProfile = {0xcde50958, 0x72e5, 0x4da2, {0x8a, 0xe3, 0x67, 0x65, 0x0c, 0xa3, 0xa5, 0xbc}};
#define QUICK_TIP_ID L"{68229EE9-0F3B-4C2B-B294-7BED234D228D}{CDE50958-72E5-4DA2-8AE3-67650CA3A5BC}"

// 可掛載的語言：繁體中文（香港）、（台灣）
const LANGID kLangHK = 0x0C04, kLangTW = 0x0404;
const wchar_t kImeName[] = L"速成輸入法";

extern HINSTANCE g_dll;
extern LONG g_objects;

#define IDI_APP 1
#define IDI_ENGLISH 2
#define IDI_TRADITIONAL 3
#define IDI_SIMPLIFIED 4
#define IDR_TABLE 10
#define IDR_PHRASES 11
#define IDR_SIMPLIFIED 12
