#include "Game.h"
#include "../Engine/Utils/FrameTiming.h"
#include "../Scene/GamePlay/GamePlayScene.h"
#include "../Scene/Title/TitleScene.h"
#include "../Scene/GameOver/GameOverScene.h"
#include <string_view>

#include <memory> // make_unique

namespace {
    // 画面に配置するスプライトやモデルの大きさ・色・姿勢。
    const cg2Engine::Vector2 kDemoStatusLabelSize{ 256.0f, 48.0f };

}

void Game::Initialize() {
    cg2Engine::Framework::Initialize();

    // WindowsAPI初期化
    winApp_ = std::make_unique<cg2Engine::WinApp>();
    winApp_->Initialize();

    // DirectX初期化
    dxCommon_ = std::make_unique<cg2Engine::DirectXCommon>();
    dxCommon_->Initialize(winApp_.get());

    // SrvManager 初期化
    srvManager_ = std::make_unique<cg2Engine::SrvManager>();
    srvManager_->Initialize(dxCommon_.get());

    // ★ ここで先に TextureManager を初期化
    cg2Engine::TextureManager::GetInstance()->Initialize(dxCommon_.get(), srvManager_.get());

    // SpriteCommon の初期化
    spriteCommon_ = std::make_unique<cg2Engine::SpriteCommon>();
    spriteCommon_->Initialize(dxCommon_.get(), srvManager_.get());

    // 日本語を画像で表示し、実行環境のフォントや文字コードに依存させない。
    demoStatusLight_ = dxCommon_->CreateBufferResource(sizeof(cg2Engine::DirectionalLight));
    cg2Engine::DirectionalLight* demoLight = nullptr;
    demoStatusLight_->Map(0, nullptr, reinterpret_cast<void**>(&demoLight));
    *demoLight = {};
    demoLight->color = { 1, 1, 1, 1 };
    demoLight->direction = { 0, -1, 0 };
    demoLight->intensity = 1.0f;
    demoStatusLabel_ = std::make_unique<cg2Engine::Sprite>();
    demoStatusLabel_->Initialize(spriteCommon_.get(), demoStatusLight_.Get(), "Resources/hud/demo_status.png");
    demoStatusLabel_->SetPosition({ static_cast<float>(cg2Engine::WinApp::kClientWidth) - 276.0f, 20.0f });
    demoStatusLabel_->SetSize(kDemoStatusLabelSize);
    demoStatusLabel_->Update();

    // 3d オブジェクト共通を初期化する
    object3dCommon_ = std::make_unique<cg2Engine::Object3dCommon>();
    object3dCommon_->Initialize(dxCommon_.get(), srvManager_.get());

    // 骨のデバッグ表示で使う線描画の共通設定を初期化する
    line3dCommon_ = std::make_unique<cg2Engine::Line3DCommon>();
    line3dCommon_->Initialize(dxCommon_.get(), srvManager_.get());


    // ★ カメラ生成 & デフォルトカメラに設定
    camera_ = std::make_unique<cg2Engine::Camera>();

    object3dCommon_->SetDefaultCamera(camera_.get());

    // ImGui用の初期回転も合わせる
    cg2Engine::Vector3 camRotate = { 1.2f, 0.0f, 0.0f };

    // ImGui用の初期位置も合わせる
    cg2Engine::Vector3 camTranslate = { 0.0f, 20.0f, -6.0f };

    camera_->SetRotate(camRotate);
    camera_->SetTranslate(camTranslate);

    // 3D オブジェクト（元コードにあったので移植）
    object3d_ = std::make_unique<cg2Engine::Object3d>();
    object3d_->Initialize(object3dCommon_.get());

    // モデル共通処理
    modelCommon_ = std::make_unique<cg2Engine::ModelCommon>();
    modelCommon_->Initialize(dxCommon_.get(), srvManager_.get());


    // ★ ParticleCommon 初期化
    particleCommon_ = std::make_unique<cg2Engine::ParticleCommon>();
    particleCommon_->Initialize(dxCommon_.get(), srvManager_.get());

#ifdef USE_IMGUI
    imguiManager_ = std::make_unique<cg2Engine::ImGuiManager>();
    imguiManager_->Initialize(
        winApp_.get(),
        dxCommon_.get(),
        srvManager_.get(),
        srvManager_->GetDescriptorHeap()
    );
#endif

    // 3Dモデルマネージャー（Initializeは共通なのでGameに残す）
    cg2Engine::ModelManager::GetInstance()->Initialize(dxCommon_.get(), srvManager_.get());

    // 入力の初期化（共通なのでGameに残す）
    input_ = std::make_unique<cg2Engine::Input>();
    input_->Initialize(winApp_.get());

    // Game::Initialize() の後半
    offscreenRenderer_ = std::make_unique<cg2Engine::OffscreenRenderer>();
    offscreenRenderer_->Initialize(dxCommon_.get(), srvManager_.get());
     // ========== 改善後 ==========

     // 1. 各種ポインタを SceneContext にまとめる
    cg2Engine::SceneContext context;
    context.dxCommon = dxCommon_.get();
    context.srvManager = srvManager_.get();
    context.spriteCommon = spriteCommon_.get();
    context.object3dCommon = object3dCommon_.get();
    context.line3dCommon = line3dCommon_.get();
    context.modelCommon = modelCommon_.get();
    context.particleCommon = particleCommon_.get();
    context.camera = camera_.get();
    context.input = input_.get();
    // ゲーム内の音をすべて消すため、音声再生の管理を作成・接続しない。
    context.sound = nullptr;
    context.offscreenRenderer = offscreenRenderer_.get();
#ifdef USE_IMGUI
    context.isDebugMode = &isDebugMode_;
#endif

    // 2. SceneManager を作り、Context を「1回だけ」預ける
    sceneManager_ = std::make_unique<cg2Engine::SceneManager>();
    sceneManager_->SetContext(context);

    // 起動指定に合わせて、通常プレイ・展示・演出確認の入口を選ぶ。
    const std::wstring_view commandLine = GetCommandLineW();
    if (commandLine.find(L"--clear-demo") != std::wstring_view::npos) {
        // 起動時に、ボス撃破からリザルトまでの自動デモを始める。
        auto scene = std::make_unique<GamePlayScene>();
        scene->EnableClearDemo();
        sceneManager_->SetNextScene(std::move(scene));
    } else if (commandLine.find(L"--gameover-demo") != std::wstring_view::npos) {
        // 展示用の起動では、タイトル操作なしで自動プレイを始める。
        auto scene = std::make_unique<GamePlayScene>();
        scene->EnableGameOverDemo();
        sceneManager_->SetNextScene(std::move(scene));
    } else if (commandLine.find(L"--preview-death") != std::wstring_view::npos) {
        auto scene = std::make_unique<GamePlayScene>();
        scene->EnableDeathPreview();
        sceneManager_->SetNextScene(std::move(scene));
    } else if (commandLine.find(L"--boss") != std::wstring_view::npos) {
        // ボス戦の調整を、通常ステージの攻略なしで確認するための起動指定。
        auto scene = std::make_unique<GamePlayScene>();
        scene->EnableBossPreview();
        sceneManager_->SetNextScene(std::move(scene));
    } else if (commandLine.find(L"--tutorial") != std::wstring_view::npos) {
        // 確認用に、タイトルを飛ばしてチュートリアルから始める。
        auto scene = std::make_unique<GamePlayScene>();
        scene->EnableTutorial();
        sceneManager_->SetNextScene(std::move(scene));
    } else if (commandLine.find(L"--preview-gameover") != std::wstring_view::npos) {
        sceneManager_->SetNextScene(std::make_unique<GameOverScene>());
    } else {
        sceneManager_->SetNextScene(std::make_unique<TitleScene>());
    }

}

void Game::Update() {
    cg2Engine::Framework::Update();

    // 前のフレームで破棄したスキニング付きモデルのバッファを、GPUの完了後に解放する。
    if (object3dCommon_) { object3dCommon_->ReleaseRetiredSkinClusters(); }

    // メッセージ処理（元 while 内の先頭）
    if (winApp_ && winApp_->ProcessMessage()) {
        RequestEnd();
        return;
    }

    if (input_) {
        input_->Update();

        if (input_->TriggerKey(DIK_0)) {
            OutputDebugStringA("push 0\n");
        }
    }

    const bool demoActive = sceneManager_ && sceneManager_->IsDemo();
    if (offscreenRenderer_ && input_) {
        offscreenRenderer_->Update(
            // ポーズ中は衝撃波などの画面エフェクトも同じ状態で止める。
            sceneManager_ && sceneManager_->IsPaused() ? 0.0f : cg2Engine::frameTiming::kSecondsPerFrame,
            input_->GetMousePosition(),
            // デモ中は右クリックによる画面側の操作も受け付けない。
            !demoActive && input_->PushMouseRight());
    }


    // F6でボス戦の自動デモを始め、デモ中にもう一度押すとタイトルへ戻す。
    const bool toggleDemo = winApp_ && winApp_->ConsumeDemoToggleRequest();
    if (toggleDemo && sceneManager_ && !sceneManager_->IsLoading()) {
        if (demoActive) {
            sceneManager_->SetNextScene(std::make_unique<TitleScene>());
        } else {
            auto scene = std::make_unique<GamePlayScene>();
            scene->EnableClearDemo();
            sceneManager_->SetNextScene(std::move(scene));
        }
    }

#ifdef USE_IMGUI
    // 調整中の画面を、タイトルや本編からF8ですぐに確認できるようにする。
    if (!demoActive && !toggleDemo && input_ && sceneManager_ && input_->TriggerKey(DIK_F8)) {
        sceneManager_->SetNextScene(std::make_unique<GameOverScene>());
    }

    // F1を押した瞬間にデバッグモードを切り替える
    if (!demoActive && !toggleDemo && input_->TriggerKey(DIK_F1) && !(sceneManager_ && sceneManager_->IsPaused())) {
        isDebugMode_ = !isDebugMode_;
    }
#endif


    if (sceneManager_) {
        sceneManager_->Update();
    }
}

void Game::Draw() {
    if (!dxCommon_) { return; }
    // 初期化の重い処理を、発砲・破壊・フェードの演出中に見せない。
    if (sceneManager_ && sceneManager_->IsLoading()) {
        DrawLoadingScreen();
        return;
    }

    // 前のフレームや別シーンの銃口の光を消し、現在のシーンで再設定する。
    if (object3dCommon_) { object3dCommon_->ClearMuzzleLight(); }

#ifdef USE_IMGUI
    // ImGuiを初期化している間は毎フレーム開始処理を行う
    if (imguiManager_) {
        imguiManager_->Begin();

        // デバッグモードのときだけ各種デバッグUIを描画する
        if (isDebugMode_ && sceneManager_) {
            sceneManager_->DrawImGui();
        }

        imguiManager_->End();
    }
#endif


    // 通常画面を描く前に、光の視点から人や壁の深度を保存する。
    if (object3dCommon_ && camera_) {
        const cg2Engine::Vector3 cameraPosition = camera_->GetTranslate();
        object3dCommon_->BeginShadowPass({ cameraPosition.x, 0.0f, cameraPosition.z });
        if (sceneManager_) { sceneManager_->DrawShadow(); }
        object3dCommon_->EndShadowPass();
    }

    if (offscreenRenderer_) {
        // 影用の描画先・画面範囲を、通常画面用のものへ切り替える。
        offscreenRenderer_->PreDrawScene();
    }

    if (sceneManager_) {
        sceneManager_->Draw();
    }

    if (offscreenRenderer_) {
        if (offscreenRenderer_->IsBloomEnabled()) {
            // 床・キャラクター・UIを描き直さず、指定された光だけをBloomへ渡す。
            offscreenRenderer_->BeginBloomMask();
            if (sceneManager_) { sceneManager_->DrawBloom(); }
        }
        offscreenRenderer_->DrawToBackBuffer();
    }

    // 波動などで背景を加工した後に、影響を受けないUIを重ねる
    if (sceneManager_) {
        sceneManager_->DrawOverlay();
    }
    // 画面のぼかしや暗転より前面へ表示し、展示中だと常に分かるようにする。
    DrawDemoStatus();

#ifdef USE_IMGUI
    // ImGuiを実際に描画する
    if (imguiManager_) {
        imguiManager_->Draw();
    }
#endif

    dxCommon_->PostDraw();
}


void Game::DrawDemoStatus() {
    // 通常プレイへ戻ったら、デモ専用の表示も消す。
    if (!sceneManager_ || !sceneManager_->IsDemo() || !demoStatusLabel_) { return; }
    // 画面効果の後にも、デモ表示のSpriteが使う深度バッファを設定する。
    auto* commandList = dxCommon_->GetCommandList();
    const auto rtv = dxCommon_->GetCurrentBackBufferRTVHandle();
    const auto dsv = dxCommon_->GetDSVHandle();
    commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    spriteCommon_->CommonDrawSetting();
    demoStatusLabel_->Draw();
}

void Game::DrawLoadingScreen() {
    // 通常の描画と同じ経路でコマンドを送信し、準備したGPUデータも反映する。
    dxCommon_->PreDraw();
    auto* commandList = dxCommon_->GetCommandList();
    const auto rtv = dxCommon_->GetCurrentBackBufferRTVHandle();
    // 読み込みが終わるまでは文字を出さず、タイトルの登場につながる黒画面にする。
    const float background[] = { 0.0f, 0.0f, 0.0f, 1.0f };
    commandList->ClearRenderTargetView(rtv, background, 0, nullptr);
    DrawDemoStatus();
    dxCommon_->PostDraw();
}

void Game::Finalize() {

    // シーンを先に落とす
    sceneManager_.reset();

    // 表示用Spriteは、参照している画像やライトより先に解放する。
    demoStatusLabel_.reset();
    demoStatusLight_.Reset();

    cg2Engine::ModelManager::GetInstance()->Finalize();
    cg2Engine::TextureManager::GetInstance()->Finalize();

#ifdef USE_IMGUI
    if (imguiManager_) {
        imguiManager_->Finalize();
    }
    imguiManager_.reset();
#endif

    offscreenRenderer_.reset();

    particleCommon_.reset();
    modelCommon_.reset();
    object3d_.reset();
    line3dCommon_.reset();
    object3dCommon_.reset();
    spriteCommon_.reset();
    input_.reset();
    camera_.reset();

    srvManager_.reset();
    dxCommon_.reset();

    if (winApp_) {
        winApp_->Finalize();
    }
    winApp_.reset();

    cg2Engine::Framework::Finalize();
}
