#pragma once
#include <map>
#include "Model.h"
#include <memory>
#include <string>

namespace cg2Engine {

class ModelManager {
public:
    void Initialize(DirectXCommon* dxCommon, SrvManager* srvManager);

    // インスタンス取得（シングルトン）
    static ModelManager* GetInstance();

    // 終了（インスタンス破棄）
    void Finalize();

    // モデル検索
    Model* FindModel(const std::string& filePath);

    // ロードモデル
    void LoadModel(const std::string& filePath);

    // コンストラクタ / デストラクタ
    ModelManager() = default;
    ~ModelManager() = default;
private:

    // シングルトン：唯一のインスタンス
    static std::unique_ptr<ModelManager> sInstance;

    // コピー禁止
    ModelManager(const ModelManager&) = delete;
    ModelManager& operator=(const ModelManager&) = delete;

private:
    // モデルデータ
    std::map<std::string, std::unique_ptr<Model>> models_;

    std::unique_ptr<ModelCommon> modelCommon_ = nullptr;
};

} // cg2Engine 名前空間の終わり
