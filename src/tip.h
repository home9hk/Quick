// 鍵盤清單元件（tip.cpp）與主程式（main.cpp）的共同約定。GUID 發佈後不可更改。
#pragma once
#include <windows.h>

const wchar_t kMainClass[] = L"QuickIME.Main";
const UINT WM_TIP = WM_APP + 10;  // wParam: 1 = 使用者在鍵盤清單選了本輸入法，0 = 已切走

const GUID CLSID_QuickTip = {0x68229ee9, 0x0f3b, 0x4c2b, {0xb2, 0x94, 0x7b, 0xed, 0x23, 0x4d, 0x22, 0x8d}};
const GUID GUID_QuickProfile = {0xcde50958, 0x72e5, 0x4da2, {0x8a, 0xe3, 0x67, 0x65, 0x0c, 0xa3, 0xa5, 0xbc}};
#define QUICK_TIP_ID L"{68229EE9-0F3B-4C2B-B294-7BED234D228D}{CDE50958-72E5-4DA2-8AE3-67650CA3A5BC}"

// 可掛載的語言：繁體中文（香港）、（台灣）
const LANGID kLangHK = 0x0C04, kLangTW = 0x0404;
