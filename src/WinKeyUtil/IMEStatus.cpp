#include "pch.h"
#include "ImeIndicator.h"

#include <imm.h>
#pragma comment(lib, "imm32.lib")

bool IsIME_NativeMode(DWORD tid, HWND hWnd) {
	// Korean keyboard layout + native (Hangul) conversion mode
	bool bKorean {};
	auto langID = LOWORD((UINT_PTR)GetKeyboardLayout(tid));
	if (PRIMARYLANGID(langID) == LANG_KOREAN) {
		HWND hWndIME = ImmGetDefaultIMEWnd(hWnd);
		if (hWndIME) {
			constexpr WPARAM IMC_GETCONVERSIONMODE = 0x0001;
			constexpr WPARAM IMC_GETOPENSTATUS = 0x0005;
			DWORD_PTR fMode{}, fOpen{};
			auto okOpen = SendMessageTimeoutW(hWndIME, WM_IME_CONTROL, IMC_GETOPENSTATUS, 0, SMTO_ABORTIFHUNG, 50, &fOpen);
			auto ok = SendMessageTimeoutW(hWndIME, WM_IME_CONTROL, IMC_GETCONVERSIONMODE, 0, SMTO_ABORTIFHUNG, 50, &fMode);
			bKorean = okOpen and fOpen and ok and (fMode & IME_CMODE_NATIVE);

			//Trace(L"  IME lang={:#06x} imeWnd={} conv(ok={})={:#x} open(ok={})={} -> {}", langID, WndStr(hWndIME),
			//	ok != 0, (unsigned)fMode, okOpen != 0, (unsigned)fOpen, bKorean ? L"Korean" : L"English");
		}
	}
	//else
	//	Trace(L"  IME lang={:#06x} (not Korean)", langID);
	return bKorean;
}

