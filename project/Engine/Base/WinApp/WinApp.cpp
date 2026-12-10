#include "WinApp.h"
#pragma comment(lib, "winmm.lib")
#ifdef USE_IMGUI
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
	HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

namespace cg2Engine {

void WinApp::Initialize() {
	HRESULT hr = CoInitializeEx(0, COINIT_MULTITHREADED);

	timeBeginPeriod(1); // タイマーの分解能を1msに設定

	// --- ウィンドウ作成 ---
	wc_.lpfnWndProc = WindowProc;
	wc_.hInstance = GetModuleHandle(nullptr);
	wc_.lpszClassName = L"MyWindowClass";
	wc_.hCursor = LoadCursor(nullptr, IDC_ARROW);
    // DirectXの準備が終わる前も、ウィンドウの背景を黒にして白い点滅を防ぐ。
    wc_.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	RegisterClass(&wc_);

	// クライアント領域サイズ調整
	RECT wrc = { 0, 0, kClientWidth, kClientHeight };
	AdjustWindowRect(&wrc, WS_OVERLAPPEDWINDOW, false);

	hwnd_ = CreateWindow(
		wc_.lpszClassName,
		L"My DirectX12 App",
		WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT,
		wrc.right - wrc.left,
		wrc.bottom - wrc.top,
		nullptr, nullptr, wc_.hInstance, nullptr);

	assert(hwnd_);
	ShowWindow(hwnd_, SW_SHOW);

}

void WinApp::Update() {

}

void WinApp::Finalize() {
	CloseWindow(hwnd_);
	CoUninitialize();
}

LRESULT CALLBACK WinApp::WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
#ifdef USE_IMGUI
	// ImGui用ウィンドウプロシージャ呼び出し
	if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam)) {
		return true;
	}
#endif
	switch (msg) {
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProc(hwnd, msg, wparam, lparam);
}

bool WinApp::ProcessMessage() {
	MSG msg{};

	// そのフレームで溜まっている Windows メッセージを全部処理する
	while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
        // 押下をWindowsメッセージで保存し、フレーム間の短い入力にも反応する。
        // 押しっぱなしの自動リピートでは、開始と終了を連続で切り替えない。
        if (msg.hwnd == hwnd_ && msg.message == WM_KEYDOWN && msg.wParam == VK_F6 &&
            (msg.lParam & (static_cast<LPARAM>(1) << 30)) == 0) {
            demoToggleRequested_ = true;
        }
		TranslateMessage(&msg);
		DispatchMessage(&msg);

		// 終了メッセージが来たらすぐ終了要求を返す
		if (msg.message == WM_QUIT) {
			return true;
		}
	}

	return false;
}

} // cg2Engine 名前空間の終わり
