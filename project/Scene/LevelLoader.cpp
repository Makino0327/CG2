#include "LevelLoader.h"
#include <numbers>
#include <cassert>
#include <fstream>
#include <cstdint>
#include <unordered_map>
#include "../externals/nlohmann/json.hpp" // JSON 読み込み用ライブラリ

using json = nlohmann::json;

void LevelNavMeshData::BuildLinks() {
    // 再読み込みや空の地図への切り替えで、前の接続情報が残らないようにする。
    neighbors.clear();
    neighbors.resize(triangles.size());
    std::unordered_map<uint64_t, std::int32_t> edgeOwners;
    edgeOwners.reserve(triangles.size()*3);

    for (std::int32_t triangleIndex = 0; triangleIndex < static_cast<std::int32_t>(triangles.size()); ++triangleIndex) {
        const LevelNavMeshTriangle& triangle = triangles[triangleIndex];
        const std::int32_t indices[] = { triangle.index0, triangle.index1, triangle.index2 };
        for (std::int32_t edge = 0; edge < 3; ++edge) {
            const std::int32_t a = indices[edge], b = indices[(edge+1)%3];
            // 不正な頂点を参照する辺は接続しない。
            if (a < 0 || b < 0 || a >= static_cast<std::int32_t>(vertices.size()) || b >= static_cast<std::int32_t>(vertices.size())) {
                continue;
            }
            // 辺の向きに依存しないキーを作り、同じ辺を持つ三角形を結ぶ。
            const uint64_t low = static_cast<uint32_t>(a < b ? a : b);
            const uint64_t high = static_cast<uint32_t>(a < b ? b : a);
            const uint64_t key = (low << 32) | high;
            const auto [owner, inserted] = edgeOwners.emplace(key, triangleIndex);
            if (!inserted && owner->second != triangleIndex) {
                neighbors[triangleIndex].push_back(owner->second);
                neighbors[owner->second].push_back(triangleIndex);
            }
        }
    }
}

// 度をラジアンへ変換する
static float ToRadian(float degree) {
    return degree * std::numbers::pi_v<float> / 180.0f;
}

// JSON 配列から Vector3 を作る
static cg2Engine::Vector3 ReadVector3(const json& array) {
    assert(array.is_array()); // 配列であることを確認
    assert(array.size() == 3); // xyz の 3 要素であることを確認

    return cg2Engine::Vector3{
        static_cast<float>(array[0]),
        static_cast<float>(array[1]),
        static_cast<float>(array[2])
    };
}

// JSON の NavMesh 情報を読む
static LevelNavMeshData ParseNavMesh(const json& navMeshJson) {
    LevelNavMeshData navMeshData{};

    if (!navMeshJson.is_object()) {
        return navMeshData;
    }

    if (navMeshJson.contains("vertices")) {
        for (const json& vertexJson : navMeshJson["vertices"]) {
            assert(vertexJson.is_array());
            assert(vertexJson.size() == 3);

            // Blender: X右, Y奥, Z上
            // Game   : X右, Y上, Z奥
            cg2Engine::Vector3 vertex{};
            vertex.x = static_cast<float>(vertexJson[0]);
            vertex.y = static_cast<float>(vertexJson[2]);
            vertex.z = static_cast<float>(vertexJson[1]);
            navMeshData.vertices.push_back(vertex);
        }
    }

    if (navMeshJson.contains("triangles")) {
        for (const json& triangleJson : navMeshJson["triangles"]) {
            assert(triangleJson.is_array());
            assert(triangleJson.size() == 3);

            LevelNavMeshTriangle triangle{};
            triangle.index0 = triangleJson[0].get<std::int32_t>();
            triangle.index1 = triangleJson[1].get<std::int32_t>();
            triangle.index2 = triangleJson[2].get<std::int32_t>();
            navMeshData.triangles.push_back(triangle);
        }
    }

    return navMeshData;
}

// JSON の 1 オブジェクト分を再帰的に読む
static LevelObjectData ParseObject(const json& objectJson) {
    assert(objectJson.contains("type")); // type は必須
    assert(objectJson.contains("name")); // name は必須
    assert(objectJson.contains("transform")); // transform は必須

    LevelObjectData objectData{};

    objectData.type = objectJson["type"].get<std::string>(); // オブジェクト種別を読む
    objectData.name = objectJson["name"].get<std::string>(); // オブジェクト名を読む

    if (objectJson.contains("file_name")) {
        objectData.fileName = objectJson["file_name"].get<std::string>(); // モデル名を読む
    }

    // Blender側で設定したゲーム用の種類を読む
    if (objectJson.contains("object_kind")) {
        objectData.objectKind = objectJson["object_kind"].get<std::string>();
    }

    // テレポーターが持つ移動先レベルJSONを読む
    if (objectJson.contains("target_level")) {
        objectData.targetLevel = objectJson["target_level"].get<std::string>();
    }

    // Blenderで増援地点に設定した発電機の名前を読む。
    if (objectJson.contains("target_generator")) {
        objectData.targetGenerator = objectJson["target_generator"].get<std::string>();
    }

    const json& transform = objectJson["transform"];

    // Blender座標系からゲーム座標系へ変換して位置を入れる
    // Blender: X右, Y奥, Z上
    // Game   : X右, Y上, Z奥
    objectData.translation.x = static_cast<float>(transform["translation"][0]); // Xはそのまま
    objectData.translation.y = static_cast<float>(transform["translation"][2]); // Blender Z -> Game Y
    objectData.translation.z = static_cast<float>(transform["translation"][1]); // Blender Y -> Game Z

    // Blender座標系からゲーム座標系へ変換して回転を入れる
    objectData.rotation.x = -static_cast<float>(transform["rotation"][0]); // 軸の向き差を吸収するため符号反転
    objectData.rotation.y = static_cast<float>(transform["rotation"][2]);  // Blender Z -> Game Y
    objectData.rotation.z = static_cast<float>(transform["rotation"][1]);  // Blender Y -> Game Z

    // Blender座標系からゲーム座標系へ変換してスケールを入れる
    objectData.scaling.x = static_cast<float>(transform["scaling"][0]); // Xはそのまま
    objectData.scaling.y = static_cast<float>(transform["scaling"][2]); // Blender Z -> Game Y
    objectData.scaling.z = static_cast<float>(transform["scaling"][1]); // Blender Y -> Game Z

    // Blenderは度数法で出力しているので、ゲーム用にラジアンへ変換する
    objectData.rotation.x = ToRadian(objectData.rotation.x);
    objectData.rotation.y = ToRadian(objectData.rotation.y);
    objectData.rotation.z = ToRadian(objectData.rotation.z);

    // コライダー情報があるなら読む
    objectData.collider.hasCollider = false;
    if (objectJson.contains("collider")) {
        const json& colliderJson = objectJson["collider"];

        objectData.collider.hasCollider = true;
        objectData.collider.type = colliderJson["type"].get<std::string>();

        // Blender座標系からゲーム座標系へ変換してコライダー中心を入れる
        objectData.collider.center.x = static_cast<float>(colliderJson["center"][0]); // Xはそのまま
        objectData.collider.center.y = static_cast<float>(colliderJson["center"][2]); // Blender Z -> Game Y
        objectData.collider.center.z = static_cast<float>(colliderJson["center"][1]); // Blender Y -> Game Z

        // Blender座標系からゲーム座標系へ変換してコライダーサイズを入れる
        objectData.collider.size.x = static_cast<float>(colliderJson["size"][0]); // Xはそのまま
        objectData.collider.size.y = static_cast<float>(colliderJson["size"][2]); // Blender Z -> Game Y
        objectData.collider.size.z = static_cast<float>(colliderJson["size"][1]); // Blender Y -> Game Z
    }

    if (objectJson.contains("children")) {
        for (const json& childJson : objectJson["children"]) {
            objectData.children.push_back(ParseObject(childJson)); // 子オブジェクトを再帰的に追加
        }
    }

    return objectData;
}

LevelData LevelLoader::LoadFile(const std::string& filePath) {
    std::ifstream file(filePath); // JSON ファイルを開く
    assert(file.is_open()); // 開けなければ停止

    json rootJson;
    file >> rootJson; // JSON 全体を読み込む

    assert(rootJson.contains("name")); // ルート名があることを確認
    assert(rootJson.contains("objects")); // objects 配列があることを確認

    LevelData levelData{};
    levelData.name = rootJson["name"].get<std::string>(); // レベル名を読む

    for (const json& objectJson : rootJson["objects"]) {
        levelData.objects.push_back(ParseObject(objectJson)); // 直下のオブジェクトを順番に読む
    }

    if (rootJson.contains("nav_mesh")) {
        levelData.navMesh = ParseNavMesh(rootJson["nav_mesh"]);
    }

    return levelData;
}
