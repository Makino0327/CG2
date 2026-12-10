#include "ModelManager.h"

namespace cg2Engine {

std::unique_ptr<ModelManager> ModelManager::sInstance = nullptr;

void ModelManager::Initialize(DirectXCommon* dxCommon, SrvManager* srvManager) {
    modelCommon_ = std::make_unique<ModelCommon>();
    modelCommon_->Initialize(dxCommon, srvManager);

}

ModelManager* ModelManager::GetInstance() {
    if (!sInstance) {
        sInstance = std::make_unique<ModelManager>();
    }
    return sInstance.get();
}

void ModelManager::Finalize() {
    sInstance.reset();
}

void ModelManager::LoadModel(const std::string& filePath) {
    // 読み込み済みモデルを検索
    if (models_.contains(filePath)) {
        return;
    }

    // モデルの生成とファイル読み込み、初期化
    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(modelCommon_.get(), "Resources", filePath);

    // モデルをmapコンテナに格納する
    models_.insert(std::make_pair(filePath, std::move(model)));

}

Model* ModelManager::FindModel(const std::string& filePath) {
    //読み込み済みモデルを検索
    if (models_.contains(filePath)) {
        return models_.at(filePath).get();
    }
    return nullptr;
}

} // cg2Engine 名前空間の終わり
