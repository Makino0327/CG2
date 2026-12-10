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
#include "../Engine/Math/Math.h"
#include "../Engine/Input/Input.h"
#include "../Engine/Base/Srv/SrvManager.h"
#include "../Engine/Base/DirectX/DirectXCommon.h"
#include "../Engine/Graphics2D/Sprite/SpriteCommon.h"
#include "../Engine/Graphics2D/Sprite/Sprite.h"
#include "../Engine/Graphics2D/Texture/TextureManager.h"
#include "../Engine/Graphics3D/Object3d/Object3dCommon.h"
#include "../Engine/Graphics3D/Object3d/Object3d.h"
#include "../Engine/Graphics3D/Object3d/Line3DCommon.h"
#include "../Engine/Graphics3D/Model/ModelCommon.h"
#include "../Engine/Graphics3D/Model/ModelManager.h"
#include "../Engine/Particle/ParticleCommon.h"
#include "../Engine/Particle/Particle.h"
#include "../Game/Camera/Camera.h"
#include "../Engine/Base/Srv/SrvManager.h"
#include "../Engine/Base/ImGui/ImGuiManager.h"
#include "Framework.h"
#include "../Scene/BaseScene.h"    // ★追加
#include "../Scene/SceneManager.h"
#include "../Engine/Base/WinApp/WinApp.h"
#include "../Engine/Base/Offscreen/OffscreenRenderer.h"

// ライブラリリンク（ここにまとめておく）
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "dxcompiler.lib")
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "xinput.lib")

class GamePlayScene; // ★追加（インクルード名は増やさない）
class TitleScene;

class Game : public cg2Engine::Framework {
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

    std::unique_ptr<cg2Engine::WinApp> winApp_;
    std::unique_ptr<cg2Engine::Input> input_;
    std::unique_ptr<cg2Engine::DirectXCommon> dxCommon_;
    std::unique_ptr<cg2Engine::SrvManager> srvManager_;
    std::unique_ptr<cg2Engine::SpriteCommon> spriteCommon_;
    std::unique_ptr<cg2Engine::Object3dCommon> object3dCommon_;
    std::unique_ptr<cg2Engine::Line3DCommon> line3dCommon_;
    std::unique_ptr<cg2Engine::Object3d> object3d_;
    std::unique_ptr<cg2Engine::ModelCommon> modelCommon_;
    std::unique_ptr<cg2Engine::Camera> camera_;
    std::unique_ptr<cg2Engine::ParticleCommon> particleCommon_;
    std::unique_ptr<cg2Engine::ImGuiManager> imguiManager_;
    std::unique_ptr<cg2Engine::SceneManager> sceneManager_;
    std::unique_ptr<cg2Engine::OffscreenRenderer> offscreenRenderer_;
    std::unique_ptr<cg2Engine::Sprite> demoStatusLabel_;
    ComPtr<ID3D12Resource> demoStatusLight_;

#ifdef USE_IMGUI
    // デバッグUIを表示するかどうか
    bool isDebugMode_ = false;
#endif
    // カメラの回転
    cg2Engine::Vector3 cameraRotate_ = { 1.2f, 0.0f, 0.0f };

    // カメラの位置
    cg2Engine::Vector3 cameraTranslate_ = { 0.0f, 12.0f, -6.0f };

};
