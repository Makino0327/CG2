#pragma once

// 標準
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>
#include <memory>

// DirectX / COM
#include <d3d12.h>
#include <wrl.h>
using Microsoft::WRL::ComPtr;

// ImGui
#include "../externals/imgui/imgui.h"
#include "../externals/imgui/imgui_impl_win32.h"
#include "../externals/imgui/imgui_impl_dx12.h"

// 自作
#include "../engine/math/Math.h"
#include "../engine/input/Input.h"
#include "../engine/base/srv/SrvManager.h"
#include "../engine/base/DirectX/DirectXCommon.h"
#include "../engine/2d/sprite/SpriteCommon.h"
#include "../engine/2d/sprite/Sprite.h"
#include "../engine/2d/texture/TextureManager.h"
#include "../engine/3d/obj3d/Object3dCommon.h"
#include "../engine/3d/obj3d/Object3d.h"
#include "../engine/3d/obj3d/Line3DCommon.h"
#include "../engine/3d/model/ModelCommon.h"
#include "../engine/3d/model/ModelManager.h"
#include "../engine/particle/ParticleCommon.h"
#include "../engine/particle/Particle.h"
#include "../game/camera/Camera.h"
#include "../engine/base/srv/SrvManager.h"
#include "../engine/base/imgui/ImGuiManager.h"
#include "../app/Framework.h"
#include "../scene/BaseScene.h"    // ★追加
#include "../scene/SceneManager.h"
#include "../engine/base/winapp/WinApp.h"
#include "../engine/base/offscreen/OffscreenRenderer.h"

// ライブラリリンク（ここにまとめておく）
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "dxcompiler.lib")
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "xinput.lib")

class GamePlayScene; // ★追加（インクルード名は増やさない）
class TitleScene;

class Game : public CG2Engine::Framework
{
public:
    Game() = default;
    ~Game() = default;

    void Initialize()override;
    void Update()override;
    void Draw()override;
    void Finalize()override;

private:
    // シーンの準備中は、画像や文字を出さずに黒画面を描く。
    void DrawLoadingScreen();
    // デモ中の案内は、読み込みやリザルトでも右上へ重ねて表示する。
    void DrawDemoStatus();

    std::unique_ptr<CG2Engine::WinApp> winApp_;
    std::unique_ptr<CG2Engine::Input> input_;
    std::unique_ptr<CG2Engine::DirectXCommon> dxCommon_;
    std::unique_ptr<CG2Engine::SrvManager> srvManager_;
    std::unique_ptr<CG2Engine::SpriteCommon> spriteCommon_;
    std::unique_ptr<CG2Engine::Object3dCommon> object3dCommon_;
    std::unique_ptr<CG2Engine::Line3DCommon> line3dCommon_;
    std::unique_ptr<CG2Engine::Object3d> object3d_;
    std::unique_ptr<CG2Engine::ModelCommon> modelCommon_;
    std::unique_ptr<CG2Engine::Camera> camera_;
    std::unique_ptr<CG2Engine::ParticleCommon> particleCommon_;
    std::unique_ptr<CG2Engine::ImGuiManager> imguiManager_;
    std::unique_ptr<CG2Engine::SceneManager> sceneManager_;
    std::unique_ptr<CG2Engine::OffscreenRenderer> offscreenRenderer_;
    std::unique_ptr<CG2Engine::Sprite> demoStatusLabel_;
    ComPtr<ID3D12Resource> demoStatusLight_;

#ifdef USE_IMGUI
    // デバッグUIを表示するかどうか
    bool isDebugMode_ = false;
#endif
    // カメラの回転
    CG2Engine::Vector3 cameraRotate_ = { 1.2f, 0.0f, 0.0f };

    // カメラの位置
    CG2Engine::Vector3 cameraTranslate_ = { 0.0f, 12.0f, -6.0f };

};
