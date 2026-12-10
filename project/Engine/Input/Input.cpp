#include "Input.h"

namespace cg2Engine {

void Input::Initialize(WinApp* winApp) {
	// WindowsAPIをセット
	winApp_ = winApp;

	// DirectInputのインスタンス生成
	result_ = DirectInput8Create(winApp_->GetHInstance(), DIRECTINPUT_VERSION, IID_IDirectInput8, (void**)&directInput_, nullptr);
	assert(SUCCEEDED(result_));
	// キーボードデバイスの生成
	result_ = directInput_->CreateDevice(GUID_SysKeyboard, &keyboard_, nullptr);
	assert(SUCCEEDED(result_));
	// 入力データ形式のセット
	result_ = keyboard_->SetDataFormat(&c_dfDIKeyboard);
	assert(SUCCEEDED(result_));
	// 排他制御レベルのセット
	result_ = keyboard_->SetCooperativeLevel(winApp_->GetHwnd(), DISCL_FOREGROUND | DISCL_NONEXCLUSIVE | DISCL_NOWINKEY);
	assert(SUCCEEDED(result_));
}

void Input::Update() {
	// 前回のキー入力を保存
	memcpy(prevKey_, key_, sizeof(key_));
	// キーボード情報の取得開始
	keyboard_->Acquire();
	// 全キーの入力情報を取得する
	keyboard_->GetDeviceState(sizeof(key_), key_);

	// マウス座標を取得する
	POINT cursorPos{};
	GetCursorPos(&cursorPos);
	ScreenToClient(winApp_->GetHwnd(), &cursorPos);

	// 前フレームとの差分を計算する
	prevMousePosition_ = mousePosition_;
	mousePosition_.x = static_cast<float>(cursorPos.x);
	mousePosition_.y = static_cast<float>(cursorPos.y);

	mouseDelta_.x = mousePosition_.x - prevMousePosition_.x;
	mouseDelta_.y = mousePosition_.y - prevMousePosition_.y;

	// 右ボタン押下状態を更新する
	isMouseRightPressed_ = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
	// 前フレームの左ボタン状態を保存する
	wasMouseLeftPressed_ = isMouseLeftPressed_;

	// 左ボタンの状態を更新する
	isMouseLeftPressed_ = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;

}

bool Input::PushKey(BYTE keyNumber) {
	// 指定したキーを押していればtrueを返す
	if (key_[keyNumber]) {
		return true;
	}
	return false;
}

bool Input::TriggerKey(BYTE keyNumber) {
	// 前フレームで押されておらず、今フレームで押されているなら true
	if (key_[keyNumber] && !prevKey_[keyNumber]) {
		return true;
	}
	return false;
}

} // cg2Engine 名前空間の終わり
