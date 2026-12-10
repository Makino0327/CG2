#include <cstdint>
#include "Model.h"
#include "../Object3d/Object3dBindings.h"

#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "../Object3d/Object3d.h"

namespace cg2Engine {

namespace {
	// glTFがアクセサの成分型を識別するために定めた番号。
	constexpr std::int32_t kGltfUnsignedByte = 5121;
	constexpr std::int32_t kGltfUnsignedShort = 5123;
	constexpr std::int32_t kGltfUnsignedInt = 5125;
	constexpr std::int32_t kGltfFloat = 5126;


	struct GltfAccessor {
		uint32_t bufferView = 0;
		uint32_t byteOffset = 0;
		uint32_t componentType = 0;
		uint32_t count = 0;
		std::string type;
	};

	struct GltfBufferView {
		uint32_t buffer = 0;
		uint32_t byteOffset = 0;
		uint32_t byteLength = 0;
		uint32_t byteStride = 0;
	};

	std::string ReadTextFile(const std::string& filePath) {
		std::ifstream file(filePath);
		assert(file.is_open());

		std::stringstream buffer;
		buffer << file.rdbuf();
		return buffer.str();
	}

	std::vector<uint8_t> ReadBinaryFile(const std::string& filePath) {
		std::ifstream file(filePath, std::ios::binary);
		assert(file.is_open());

		file.seekg(0, std::ios::end);
		size_t size = static_cast<size_t>(file.tellg());
		file.seekg(0, std::ios::beg);

		std::vector<uint8_t> data(size);
		file.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(size));
		return data;
	}

	size_t FindMatchingBracket(const std::string& text, size_t openIndex, char openChar, char closeChar) {
		std::int32_t depth = 0;
		for (size_t i = openIndex; i < text.size(); ++i) {
			if (text[i] == openChar) {
				++depth;
			} else if (text[i] == closeChar) {
				--depth;
				if (depth == 0) {
					return i;
				}
			}
		}

		assert(false);
		return std::string::npos;
	}
	size_t FindTopLevelKey(const std::string& json, const std::string& key) {
		std::string target = "\"" + key + "\"";

		std::int32_t objectDepth = 0;
		bool inString = false;

		for (size_t i = 0; i < json.size(); ++i) {
			char c = json[i];

			// 文字列の外でだけ深さを数える
			if (!inString) {
				if (c == '{') {
					++objectDepth;
				} else if (c == '}') {
					--objectDepth;
				}
			}

			// 最上位オブジェクト直下にあるキーだけ探す
			if (!inString && objectDepth == 1) {
				if (json.compare(i, target.size(), target) == 0) {
					return i;
				}
			}

			// エスケープされていない " で文字列状態を切り替える
			if (c == '"' && (i == 0 || json[i - 1] != '\\')) {
				inString = !inString;
			}
		}

		return std::string::npos;
	}


	std::string ExtractArrayBlock(const std::string& json, const std::string& key) {
		size_t keyPos = FindTopLevelKey(json, key);
		assert(keyPos != std::string::npos);

		size_t arrayBegin = json.find('[', keyPos);
		assert(arrayBegin != std::string::npos);

		size_t arrayEnd = FindMatchingBracket(json, arrayBegin, '[', ']');
		return json.substr(arrayBegin, arrayEnd - arrayBegin + 1);
	}


	std::vector<std::string> SplitTopLevelObjects(const std::string& arrayBlock) {
		std::vector<std::string> objects;
		std::int32_t depth = 0;
		size_t objectBegin = std::string::npos;

		for (size_t i = 0; i < arrayBlock.size(); ++i) {
			if (arrayBlock[i] == '{') {
				if (depth == 0) {
					objectBegin = i;
				}
				++depth;
			} else if (arrayBlock[i] == '}') {
				--depth;
				if (depth == 0 && objectBegin != std::string::npos) {
					objects.push_back(arrayBlock.substr(objectBegin, i - objectBegin + 1));
					objectBegin = std::string::npos;
				}
			}
		}

		return objects;
	}

	bool TryFindRawValue(const std::string& objectText, const std::string& key, bool isString, std::string& outValue) {
		// std::regex は数千回呼ぶと Debug で数秒かかるため、"key": value を手で探す
		const std::string target = "\"" + key + "\"";
		for (size_t keyPos = objectText.find(target); keyPos != std::string::npos;
			keyPos = objectText.find(target, keyPos + 1)) {
			size_t i = keyPos + target.size();
			while (i < objectText.size() && std::isspace(static_cast<unsigned char>(objectText[i]))) { ++i; }
			if (i >= objectText.size() || objectText[i] != ':') { continue; }
			++i;
			while (i < objectText.size() && std::isspace(static_cast<unsigned char>(objectText[i]))) { ++i; }
			if (isString) {
				// 空文字列は対象外にする
				if (i >= objectText.size() || objectText[i] != '"') { continue; }
				const size_t end = objectText.find('"', i + 1);
				if (end == std::string::npos || end == i + 1) { continue; }
				outValue = objectText.substr(i + 1, end - i - 1);
				return true;
			}
			size_t end = i;
			while (end < objectText.size() && std::isdigit(static_cast<unsigned char>(objectText[end]))) { ++end; }
			if (end == i) { continue; }
			outValue = objectText.substr(i, end - i);
			return true;
		}
		return false;
	}

	bool TryFindUIntValue(const std::string& objectText, const std::string& key, uint32_t& outValue) {
		std::string value;
		if (!TryFindRawValue(objectText, key, false, value)) {
			return false;
		}
		outValue = static_cast<uint32_t>(std::stoul(value));
		return true;
	}

	std::string FindStringValue(const std::string& objectText, const std::string& key) {
		std::string value;
		bool found = TryFindRawValue(objectText, key, true, value);
		assert(found);
		return value;
	}

	uint32_t FindUIntValue(const std::string& objectText, const std::string& key) {
		uint32_t value = 0;
		bool found = TryFindUIntValue(objectText, key, value);
		assert(found);
		return value;
	}

	uint32_t FindUIntValueOrDefault(const std::string& objectText, const std::string& key, uint32_t defaultValue) {
		uint32_t value = defaultValue;
		TryFindUIntValue(objectText, key, value);
		return value;
	}

	std::vector<GltfAccessor> ParseAccessors(const std::string& json) {
		std::vector<GltfAccessor> accessors;
		std::string block = ExtractArrayBlock(json, "accessors");
		std::vector<std::string> objects = SplitTopLevelObjects(block);

		for (const std::string& objectText : objects) {
			GltfAccessor accessor;
			accessor.bufferView = FindUIntValue(objectText, "bufferView");
			accessor.byteOffset = FindUIntValueOrDefault(objectText, "byteOffset", 0);
			accessor.componentType = FindUIntValue(objectText, "componentType");
			accessor.count = FindUIntValue(objectText, "count");
			accessor.type = FindStringValue(objectText, "type");
			accessors.push_back(accessor);
		}

		return accessors;
	}

	std::vector<GltfBufferView> ParseBufferViews(const std::string& json) {
		std::vector<GltfBufferView> bufferViews;
		std::string block = ExtractArrayBlock(json, "bufferViews");
		std::vector<std::string> objects = SplitTopLevelObjects(block);

		for (const std::string& objectText : objects) {
			GltfBufferView bufferView;
			bufferView.buffer = FindUIntValue(objectText, "buffer");
			bufferView.byteOffset = FindUIntValueOrDefault(objectText, "byteOffset", 0);
			bufferView.byteLength = FindUIntValue(objectText, "byteLength");
			bufferView.byteStride = FindUIntValueOrDefault(objectText, "byteStride", 0);
			bufferViews.push_back(bufferView);
		}

		return bufferViews;
	}

	void ParsePrimitiveAccessorIndices(
		const std::string& meshObject,
		uint32_t& positionAccessorIndex,
		uint32_t& normalAccessorIndex,
		uint32_t& texcoordAccessorIndex,
		uint32_t& indexAccessorIndex) {
		positionAccessorIndex = FindUIntValue(meshObject, "POSITION");
		normalAccessorIndex = FindUIntValue(meshObject, "NORMAL");
		texcoordAccessorIndex = FindUIntValue(meshObject, "TEXCOORD_0");
		indexAccessorIndex = FindUIntValue(meshObject, "indices");
	}


	void ParsePrimitiveSkinAccessorIndices(
		const std::string& meshObject,
		uint32_t& jointsAccessorIndex,
		uint32_t& weightsAccessorIndex) {
		jointsAccessorIndex = FindUIntValue(meshObject, "JOINTS_0");
		weightsAccessorIndex = FindUIntValue(meshObject, "WEIGHTS_0");
	}

	std::vector<float> ParseFloatArray(const std::string& objectText, const std::string& key) {
		std::vector<float> result;

		size_t keyPos = objectText.find("\"" + key + "\"");
		if (keyPos == std::string::npos) {
			return result;
		}

		size_t arrayBegin = objectText.find('[', keyPos);
		size_t arrayEnd = FindMatchingBracket(objectText, arrayBegin, '[', ']');
		std::string arrayText = objectText.substr(arrayBegin + 1, arrayEnd - arrayBegin - 1);

		std::stringstream ss(arrayText);
		std::string valueText;
		while (std::getline(ss, valueText, ',')) {
			if (!valueText.empty()) {
				result.push_back(std::stof(valueText));
			}
		}

		return result;
	}


	struct GltfNode {
		std::string name;                 // // node 名
		Vector3 translate = { 0.0f, 0.0f, 0.0f }; // // 平行移動
		Quaternion rotate = { 0.0f, 0.0f, 0.0f, 1.0f }; // // 回転
		Vector3 scale = { 1.0f, 1.0f, 1.0f }; // // 拡大率
		std::vector<uint32_t> children;   // // 子 node の index
	};

	std::vector<uint32_t> ParseUIntArray(const std::string& objectText, const std::string& key) {
		std::vector<uint32_t> result; // // 読み取った整数配列

		size_t keyPos = objectText.find("\"" + key + "\"");
		if (keyPos == std::string::npos) {
			return result; // // key が無ければ空配列
		}

		size_t arrayBegin = objectText.find('[', keyPos);
		size_t arrayEnd = FindMatchingBracket(objectText, arrayBegin, '[', ']');
		std::string arrayText = objectText.substr(arrayBegin + 1, arrayEnd - arrayBegin - 1);

		std::stringstream ss(arrayText);
		std::string valueText;
		while (std::getline(ss, valueText, ',')) {
			if (!valueText.empty()) {
				result.push_back(static_cast<uint32_t>(std::stoul(valueText)));
			}
		}

		return result;
	}

	Vector3 ParseVector3OrDefault(const std::string& objectText, const std::string& key, const Vector3& defaultValue) {
		size_t keyPos = objectText.find("\"" + key + "\"");
		if (keyPos == std::string::npos) {
			return defaultValue; // // key が無ければ既定値
		}

		size_t arrayBegin = objectText.find('[', keyPos);
		size_t arrayEnd = FindMatchingBracket(objectText, arrayBegin, '[', ']');
		std::string arrayText = objectText.substr(arrayBegin + 1, arrayEnd - arrayBegin - 1);

		std::stringstream ss(arrayText);
		std::string valueText;
		Vector3 result = defaultValue; // // 初期値を入れておく

		std::getline(ss, valueText, ',');
		result.x = std::stof(valueText);
		std::getline(ss, valueText, ',');
		result.y = std::stof(valueText);
		std::getline(ss, valueText, ',');
		result.z = std::stof(valueText);

		return result;
	}

	Quaternion ParseQuaternionOrDefault(const std::string& objectText, const std::string& key, const Quaternion& defaultValue) {
		size_t keyPos = objectText.find("\"" + key + "\"");
		if (keyPos == std::string::npos) {
			return defaultValue; // // key が無ければ既定値
		}

		size_t arrayBegin = objectText.find('[', keyPos);
		size_t arrayEnd = FindMatchingBracket(objectText, arrayBegin, '[', ']');
		std::string arrayText = objectText.substr(arrayBegin + 1, arrayEnd - arrayBegin - 1);

		std::stringstream ss(arrayText);
		std::string valueText;
		Quaternion result = defaultValue; // // 初期値を入れておく

		std::getline(ss, valueText, ',');
		result.x = std::stof(valueText);
		std::getline(ss, valueText, ',');
		result.y = std::stof(valueText);
		std::getline(ss, valueText, ',');
		result.z = std::stof(valueText);
		std::getline(ss, valueText, ',');
		result.w = std::stof(valueText);

		return result;
	}

	std::vector<GltfNode> ParseNodes(const std::string& jsonText) {
		std::vector<GltfNode> nodes; // // glTF から読み出した node 一覧

		std::string nodesBlock = ExtractArrayBlock(jsonText, "nodes");
		std::vector<std::string> nodeObjects = SplitTopLevelObjects(nodesBlock);

		for (const std::string& nodeObject : nodeObjects) {
			GltfNode node; // // 1 つ分の node 情報

			if (nodeObject.find("\"name\"") != std::string::npos) {
				node.name = FindStringValue(nodeObject, "name");
			}

			node.translate = ParseVector3OrDefault(
				nodeObject, "translation", Vector3{ 0.0f, 0.0f, 0.0f });
			node.rotate = ParseQuaternionOrDefault(
				nodeObject, "rotation", Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f });
			node.scale = ParseVector3OrDefault(
				nodeObject, "scale", Vector3{ 1.0f, 1.0f, 1.0f });
			node.children = ParseUIntArray(nodeObject, "children");

			nodes.push_back(node);
		}

		return nodes;
	}

	Node ConvertNode(const std::vector<GltfNode>& gltfNodes, uint32_t nodeIndex) {
		const GltfNode& gltfNode = gltfNodes[nodeIndex]; // // 元の glTF node を参照
		Node result; // // 変換後の engine node

		result.name = gltfNode.name; // // 名前をコピー
		result.transform.scale = gltfNode.scale; // // scale はそのまま使う

		// // glTF は右手系なので x 軸反転で左手系へ寄せる
		result.transform.translate = {
			-gltfNode.translate.x,
			 gltfNode.translate.y,
			 gltfNode.translate.z
		};

		// // 回転方向も合わせるため y,z を反転する
		result.transform.rotate = Normalize({
			 gltfNode.rotate.x,
			-gltfNode.rotate.y,
			-gltfNode.rotate.z,
			 gltfNode.rotate.w
			});

		// // 読み込んだ TRS から localMatrix を再構築する
		result.localMatrix = MakeAffineMatrix(
			result.transform.scale,
			result.transform.rotate,
			result.transform.translate
		);

		// // 子 node を再帰的に変換して children に詰める
		for (uint32_t childIndex : gltfNode.children) {
			result.children.push_back(ConvertNode(gltfNodes, childIndex));
		}

		return result;
	}

	uint32_t ParseRootNodeIndex(const std::string& jsonText) {
		std::string scenesBlock = ExtractArrayBlock(jsonText, "scenes");
		std::vector<std::string> sceneObjects = SplitTopLevelObjects(scenesBlock);
		assert(!sceneObjects.empty());

		std::vector<uint32_t> rootNodes = ParseUIntArray(sceneObjects[0], "nodes");
		assert(!rootNodes.empty());

		return rootNodes[0]; // // 最初の scene の最初の node を root とする
	}

	Matrix4x4 TransposeMatrix(const Matrix4x4& matrix) {
		Matrix4x4 result{};

		for (std::int32_t row = 0; row < 4; ++row) {
			for (std::int32_t column = 0; column < 4; ++column) {
				result.m[row][column] = matrix.m[column][row];
			}
		}

		return result;
	}

	Matrix4x4 ConvertGltfMatrixToEngineMatrix(const float* matrixValues) {
		Matrix4x4 gltfMatrix{};

		for (std::int32_t row = 0; row < 4; ++row) {
			for (std::int32_t column = 0; column < 4; ++column) {
				gltfMatrix.m[row][column] = matrixValues[row * 4 + column];
			}
		}

		// glTFは列優先(column-major)でmatrixValuesを並べているため、
		// ここを row*4+column で素直に読むと、結果的に「転置された」行列が
		// 得られる。このエンジンは行ベクトル規約(平行移動はm[3][0..2])なので、
		// これは好都合で、実際に追加の転置は不要（むしろ転置すると平行移動が
		// m[0..2][3]側に移ってしまい壊れる）。simpleSkin.gltfのjoint1の
		// inverseBindMatrixで実測値を確認済み。
		Matrix4x4 result = gltfMatrix;

		// ノードのtranslate/rotateと同じく、右手系->左手系のX軸ミラーを適用する
		// (D * result * D の効果。D = diag(-1,1,1,1) なので、0行目と0列目の
		// 対角成分以外の要素の符号を反転させると等価になる)
		result.m[0][1] = -result.m[0][1];
		result.m[0][2] = -result.m[0][2];
		result.m[0][3] = -result.m[0][3];
		result.m[1][0] = -result.m[1][0];
		result.m[2][0] = -result.m[2][0];
		result.m[3][0] = -result.m[3][0];

		return result;
	}

	

	Vector4 MultiplyColor(const Vector4& left, const Vector4& right) {
		return {
			left.x * right.x,
			left.y * right.y,
			left.z * right.z,
			left.w * right.w
		};
	}

}

void Model::Initialize(ModelCommon* modelCommon,
	const std::string& directoryPath,
	const std::string& filename) {
	modelCommon_ = modelCommon;

	// 拡張子に応じてローダを切り替える
	modelData_ = LoadModelFile(directoryPath, filename);
	// OBJなどmesh側にマテリアルが無い形式は、従来のモデル全体マテリアルで補完する
	if (modelData_.material.textureFilePath.empty()) {
		modelData_.material.textureFilePath = "Resources/white1x1.png";
	}
	for (MeshData& mesh : modelData_.meshes) {
		if (mesh.material.textureFilePath.empty()) {
			mesh.material = modelData_.material;
		}
	}

	
	TextureManager::GetInstance()->LoadTexture(
		modelData_.material.textureFilePath);

	// glTFのprimitiveごとに違うテクスチャを使えるように、全mesh分を先に読む
	for (const MeshData& mesh : modelData_.meshes) {
		TextureManager::GetInstance()->LoadTexture(mesh.material.textureFilePath);
	}

	// 頂点バッファを初期化する
	InitializeVertexBuffer();

	// index バッファを初期化する
	InitializeIndexBuffer();

	// material を初期化する
	InitializeMaterial();

}

void Model::SetLightingType(LightingType lightingType) {
	// 描画時に使うモデル側の定数バッファへ反映する。
	materialData_->lightingType = static_cast<std::int32_t>(lightingType);
}

void Model::Draw(const Vector4& color) {
	Draw(color, {});
}

void Model::Draw(const Vector4& color, const MeshMaterialBuffer& meshMaterials) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];
		BindMeshMaterial(meshIndex, color, meshMaterials);

		commandList->SetGraphicsRootDescriptorTable(
			object3dBinding::kModelTexture,
			TextureManager::GetInstance()->GetSrvHandleGPU(
				mesh.material.textureFilePath));

		commandList->IASetVertexBuffers(0, 1, &vertexBufferViews_[meshIndex]);

		if (!mesh.indices.empty()) {
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				1,
				0,
				0,
				0);
		} else {
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				1,
				0,
				0);
		}
	}
}
ModelData Model::LoadModelFile(const std::string& directoryPath, const std::string& filename) {
	std::string extension;

	// 拡張子を取り出す
	if (size_t dotPos = filename.find_last_of('.'); dotPos != std::string::npos) {
		extension = filename.substr(dotPos);
	}

	if (extension == ".obj") {
		return LoadObjFile(directoryPath, filename);
	}

	if (extension == ".gltf") {
		return LoadGltfFile(directoryPath, filename);
	}

	assert(false);
	return ModelData{};
}


ModelData Model::LoadObjFile(const std::string& directoryPath, const std::string& filename) {
	ModelData modelData;

	std::string mtlFileName;
	std::string modelDirectoryPath = directoryPath;

	// objファイルが入っているフォルダを作る
	if (size_t slashPos = filename.find_last_of("/\\"); slashPos != std::string::npos) {
		modelDirectoryPath += "/" + filename.substr(0, slashPos);
	}

	{
		std::ifstream file(directoryPath + "/" + filename);
		assert(file.is_open());

		std::string line;
		while (std::getline(file, line)) {
			if (line.rfind("mtllib", 0) == 0) {
				std::istringstream s(line);
				std::string id;
				s >> id >> mtlFileName;
				break;
			}
		}
	}

	if (!mtlFileName.empty()) {
		Object3d::LoadMaterialTemplateFile(
			modelDirectoryPath,
			mtlFileName,
			modelData.material);

	}

	std::vector<Vector4> positions;
	std::vector<Vector3> normals;
	std::vector<Vector2> texcoords;
	std::string line;

	std::ifstream file(directoryPath + "/" + filename);

	std::string fileNameOnly = filename;

	// ファイル名だけを取り出す
	if (size_t slashPos = fileNameOnly.find_last_of("/\\"); slashPos != std::string::npos) {
		fileNameOnly = fileNameOnly.substr(slashPos + 1);
	}

	// plane.obj だけは今まで通り反転しない
	bool flipY = (fileNameOnly != "plane.obj");


	assert(file.is_open());

	MeshData currentMesh;
	currentMesh.name = "Default";

	while (std::getline(file, line)) {
		std::string identifier;
		std::istringstream s(line);
		s >> identifier;

		if (identifier == "v") {
			Vector4 position;
			s >> position.x >> position.y >> position.z;
			position.w = 1.0f;
			positions.push_back(position);
		} else if (identifier == "vt") {
			Vector2 texcoord;
			s >> texcoord.x >> texcoord.y;
			texcoord.y = 1.0f - texcoord.y;
			texcoords.push_back(texcoord);
		} else if (identifier == "vn") {
			Vector3 normal;
			s >> normal.x >> normal.y >> normal.z;
			normals.push_back(normal);
		} else if (identifier == "f") {
			VertexData triangle[3];

			for (int32_t faceVertex = 0; faceVertex < 3; ++faceVertex) {
				std::string vertexDefinition;
				s >> vertexDefinition;

				std::istringstream v(vertexDefinition);
				uint32_t elementIndices[3];

				for (int32_t element = 0; element < 3; ++element) {
					std::string index;
					std::getline(v, index, '/');
					elementIndices[element] = std::stoi(index);
				}

				Vector4 position = positions[elementIndices[0] - 1];
				Vector2 texcoord = texcoords[elementIndices[1] - 1];
				Vector3 normal = normals[elementIndices[2] - 1];

				if (flipY) {
					position.x *= -1.0f;
					normal.x *= -1.0f;

					float rad = 3.141592f;
					float x = position.x;
					float z = position.z;
					position.x = x * cos(rad) - z * sin(rad);
					position.z = x * sin(rad) + z * cos(rad);
				}

				triangle[faceVertex] = { position, texcoord, normal };
			}

			// 面の頂点を今まで通り 3 頂点として追加する
			currentMesh.vertices.push_back(triangle[2]);
			currentMesh.vertices.push_back(triangle[1]);
			currentMesh.vertices.push_back(triangle[0]);
		} else if (identifier == "o" || identifier == "g") {
			if (!currentMesh.vertices.empty()) {
				// ひとまず頂点数ぶんの連番 index を作る
				currentMesh.indices.resize(currentMesh.vertices.size());

				for (uint32_t index = 0; index < currentMesh.indices.size(); ++index) {
					// 0, 1, 2, 3 ... の順で index を入れる
					currentMesh.indices[index] = index;
				}

				modelData.meshes.push_back(currentMesh);
				currentMesh = MeshData();
			}

			std::string meshName;
			s >> meshName;
			currentMesh.name = meshName;
		}
	}

	if (!currentMesh.vertices.empty()) {
		// 最後の mesh に対しても連番 index を作る
		currentMesh.indices.resize(currentMesh.vertices.size());

		for (uint32_t index = 0; index < currentMesh.indices.size(); ++index) {
			// 0, 1, 2, 3 ... の順で index を入れる
			currentMesh.indices[index] = index;
		}

		modelData.meshes.push_back(currentMesh);
	}

	return modelData;
}


ModelData Model::LoadGltfFile(const std::string& directoryPath, const std::string& filename) {
	ModelData modelData;

	const std::string gltfFilePath = directoryPath + "/" + filename;
	const std::string jsonText = ReadTextFile(gltfFilePath);
	const std::vector<GltfNode> gltfNodes = ParseNodes(jsonText);
	const std::filesystem::path gltfDirectory = std::filesystem::path(gltfFilePath).parent_path();
	const std::vector<GltfAccessor> accessors = ParseAccessors(jsonText);
	const std::vector<GltfBufferView> bufferViews = ParseBufferViews(jsonText);

	auto hasTopLevelKey = [&](const std::string& key) {
		return FindTopLevelKey(jsonText, key) != std::string::npos;
	};

	auto tryFindUIntValue = [](const std::string& objectText, const std::string& key, uint32_t& outValue) {
		return TryFindUIntValue(objectText, key, outValue);
	};

	auto getAccessorPointer = [&](const GltfAccessor& accessor, const std::vector<uint8_t>& binary) {
		const GltfBufferView& bufferView = bufferViews[accessor.bufferView];
		return binary.data() + bufferView.byteOffset + accessor.byteOffset;
	};

	auto getAccessorStride = [&](const GltfAccessor& accessor, uint32_t componentSize, uint32_t componentCount) {
		const GltfBufferView& bufferView = bufferViews[accessor.bufferView];
		if (bufferView.byteStride != 0) {
			return bufferView.byteStride;
		}
		return componentSize * componentCount;
	};

	auto decodeBase64 = [](const std::string& text) {
		std::vector<uint8_t> result;
		std::int32_t values[256];
		for (std::int32_t index = 0; index < 256; ++index) {
			values[index] = -1;
		}
		const std::string table =
			"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		for (std::int32_t index = 0; index < static_cast<std::int32_t>(table.size()); ++index) {
			values[static_cast<unsigned char>(table[index])] = index;
		}

		std::int32_t currentValue = 0;
		std::int32_t bitCount = -8;
		for (unsigned char c : text) {
			if (std::isspace(c)) {
				continue;
			}
			if (c == '=') {
				break;
			}
			if (values[c] < 0) {
				continue;
			}
			currentValue = (currentValue << 6) + values[c];
			bitCount += 6;
			if (bitCount >= 0) {
				result.push_back(static_cast<uint8_t>((currentValue >> bitCount) & 0xFF));
				bitCount -= 8;
			}
		}
		return result;
	};

	std::string buffersBlock = ExtractArrayBlock(jsonText, "buffers");
	std::vector<std::string> bufferObjects = SplitTopLevelObjects(buffersBlock);
	assert(!bufferObjects.empty());
	const std::string bufferUri = FindStringValue(bufferObjects[0], "uri");
	std::vector<uint8_t> binary;
	if (bufferUri.rfind("data:", 0) == 0) {
		// glTF内にbase64で埋め込まれたバッファを読む
		const size_t commaPos = bufferUri.find(',');
		assert(commaPos != std::string::npos);
		binary = decodeBase64(bufferUri.substr(commaPos + 1));
	} else {
		// 従来通り、外部binファイルを読む
		binary = ReadBinaryFile((gltfDirectory / bufferUri).string());
	}

	std::vector<std::string> imageUris;
	if (hasTopLevelKey("images")) {
		std::string imagesBlock = ExtractArrayBlock(jsonText, "images");
		for (const std::string& imageObject : SplitTopLevelObjects(imagesBlock)) {
			if (imageObject.find("\"uri\"") != std::string::npos) {
				imageUris.push_back((gltfDirectory / FindStringValue(imageObject, "uri")).string());
			} else {
				imageUris.push_back("Resources/white1x1.png");
			}
		}
	}

	std::vector<uint32_t> textureSourceIndices;
	if (hasTopLevelKey("textures")) {
		std::string texturesBlock = ExtractArrayBlock(jsonText, "textures");
		for (const std::string& textureObject : SplitTopLevelObjects(texturesBlock)) {
			textureSourceIndices.push_back(FindUIntValue(textureObject, "source"));
		}
	}

	std::vector<MaterialData> materials;
	if (hasTopLevelKey("materials")) {
		std::string materialsBlock = ExtractArrayBlock(jsonText, "materials");
		for (const std::string& materialObject : SplitTopLevelObjects(materialsBlock)) {
			MaterialData material;
			material.textureFilePath = "Resources/white1x1.png";
			material.baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };

			std::vector<float> baseColor = ParseFloatArray(materialObject, "baseColorFactor");
			if (baseColor.size() >= 4) {
				material.baseColor = { baseColor[0], baseColor[1], baseColor[2], baseColor[3] };
			}

			uint32_t textureIndex = 0;
			if (tryFindUIntValue(materialObject, "index", textureIndex) &&
				textureIndex < textureSourceIndices.size()) {
				uint32_t imageIndex = textureSourceIndices[textureIndex];
				if (imageIndex < imageUris.size()) {
					material.textureFilePath = imageUris[imageIndex];
				}
			}

			materials.push_back(material);
		}
	}
	if (materials.empty()) {
		MaterialData defaultMaterial;
		defaultMaterial.textureFilePath = "Resources/white1x1.png";
		defaultMaterial.baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		materials.push_back(defaultMaterial);
	}

	std::vector<std::string> jointNames;
	if (hasTopLevelKey("skins")) {
		std::string skinsBlock = ExtractArrayBlock(jsonText, "skins");
		std::vector<std::string> skinObjects = SplitTopLevelObjects(skinsBlock);
		assert(!skinObjects.empty());
		const std::string& skinObject = skinObjects[0];

		std::vector<uint32_t> skinJointIndices = ParseUIntArray(skinObject, "joints");
		jointNames.resize(skinJointIndices.size());
		for (uint32_t jointIndex = 0; jointIndex < skinJointIndices.size(); ++jointIndex) {
			uint32_t nodeIndex = skinJointIndices[jointIndex];
			assert(nodeIndex < gltfNodes.size());
			jointNames[jointIndex] = gltfNodes[nodeIndex].name;
		}

		uint32_t inverseBindMatricesAccessorIndex =
			FindUIntValue(skinObject, "inverseBindMatrices");
		const GltfAccessor& inverseBindAccessor =
			accessors[inverseBindMatricesAccessorIndex];
		assert(inverseBindAccessor.componentType == kGltfFloat);
		assert(inverseBindAccessor.type == "MAT4");

		const uint8_t* inverseBindData = getAccessorPointer(inverseBindAccessor, binary);
		const uint32_t inverseBindStride = getAccessorStride(inverseBindAccessor, sizeof(float), 16);
		for (uint32_t jointIndex = 0; jointIndex < skinJointIndices.size(); ++jointIndex) {
			JointWeightData& jointWeightData =
				modelData.skinClusterData[jointNames[jointIndex]];

			const float* matrixValues =
				reinterpret_cast<const float*>(inverseBindData + jointIndex * inverseBindStride);
			jointWeightData.inverseBindPoseMatrix =
				ConvertGltfMatrixToEngineMatrix(matrixValues);
		}
	}

	std::string meshesBlock = ExtractArrayBlock(jsonText, "meshes");
	std::vector<std::string> meshObjects = SplitTopLevelObjects(meshesBlock);
	assert(!meshObjects.empty());

	uint32_t globalVertexOffset = 0;
	for (const std::string& meshObject : meshObjects) {
		std::string meshName = "GltfMesh";
		if (meshObject.find("\"name\"") != std::string::npos) {
			meshName = FindStringValue(meshObject, "name");
		}

		size_t primitiveKeyPos = meshObject.find("\"primitives\"");
		assert(primitiveKeyPos != std::string::npos);
		size_t primitiveArrayBegin = meshObject.find('[', primitiveKeyPos);
		size_t primitiveArrayEnd = FindMatchingBracket(meshObject, primitiveArrayBegin, '[', ']');
		std::string primitivesBlock =
			meshObject.substr(primitiveArrayBegin, primitiveArrayEnd - primitiveArrayBegin + 1);

		uint32_t primitiveNumber = 0;
		for (const std::string& primitiveObject : SplitTopLevelObjects(primitivesBlock)) {
			uint32_t positionAccessorIndex = 0;
			uint32_t normalAccessorIndex = 0;
			uint32_t texcoordAccessorIndex = 0;
			uint32_t indexAccessorIndex = 0;
			uint32_t jointsAccessorIndex = 0;
			uint32_t weightsAccessorIndex = 0;
			const bool hasTexcoord = tryFindUIntValue(primitiveObject, "TEXCOORD_0", texcoordAccessorIndex);
			const bool hasJoints = tryFindUIntValue(primitiveObject, "JOINTS_0", jointsAccessorIndex);
			const bool hasWeights = tryFindUIntValue(primitiveObject, "WEIGHTS_0", weightsAccessorIndex);
			const bool hasIndices = tryFindUIntValue(primitiveObject, "indices", indexAccessorIndex);

			bool foundPosition = tryFindUIntValue(primitiveObject, "POSITION", positionAccessorIndex);
			bool foundNormal = tryFindUIntValue(primitiveObject, "NORMAL", normalAccessorIndex);
			assert(foundPosition);

			const GltfAccessor& positionAccessor = accessors[positionAccessorIndex];
			assert(positionAccessor.componentType == kGltfFloat);
			assert(positionAccessor.type == "VEC3");
			const uint8_t* positionData = getAccessorPointer(positionAccessor, binary);
			const uint32_t positionStride = getAccessorStride(positionAccessor, sizeof(float), 3);

			const uint8_t* normalData = nullptr;
			uint32_t normalStride = 0;
			if (foundNormal) {
				const GltfAccessor& normalAccessor = accessors[normalAccessorIndex];
				assert(normalAccessor.componentType == kGltfFloat);
				normalData = getAccessorPointer(normalAccessor, binary);
				normalStride = getAccessorStride(normalAccessor, sizeof(float), 3);
			}

			const uint8_t* texcoordData = nullptr;
			uint32_t texcoordStride = 0;
			if (hasTexcoord) {
				const GltfAccessor& texcoordAccessor = accessors[texcoordAccessorIndex];
				assert(texcoordAccessor.componentType == kGltfFloat);
				texcoordData = getAccessorPointer(texcoordAccessor, binary);
				texcoordStride = getAccessorStride(texcoordAccessor, sizeof(float), 2);
			}

			MeshData meshData;
			meshData.name = meshName + "_" + std::to_string(primitiveNumber++);
			uint32_t materialIndex = 0;
			if (tryFindUIntValue(primitiveObject, "material", materialIndex) &&
				materialIndex < materials.size()) {
				meshData.material = materials[materialIndex];
			} else {
				meshData.material = materials[0];
			}

			meshData.vertices.resize(positionAccessor.count);
			for (uint32_t vertexIndex = 0; vertexIndex < positionAccessor.count; ++vertexIndex) {
				const float* positionValues =
					reinterpret_cast<const float*>(positionData + vertexIndex * positionStride);
				Vector4 position = {
					positionValues[0],
					positionValues[1],
					positionValues[2],
					1.0f
				};

				Vector3 normal = { 0.0f, 1.0f, 0.0f };
				if (normalData) {
					const float* normalValues =
						reinterpret_cast<const float*>(normalData + vertexIndex * normalStride);
					normal = { normalValues[0], normalValues[1], normalValues[2] };
				}

				Vector2 texcoord = { 0.0f, 0.0f };
				if (texcoordData) {
					const float* texcoordValues =
						reinterpret_cast<const float*>(texcoordData + vertexIndex * texcoordStride);
					texcoord = { texcoordValues[0], 1.0f - texcoordValues[1] };
				}

				// glTFは右手座標系なので、エンジン側に合わせてXを反転する
				position.x *= -1.0f;
				normal.x *= -1.0f;

				meshData.vertices[vertexIndex].position = position;
				meshData.vertices[vertexIndex].texcoord = texcoord;
				meshData.vertices[vertexIndex].normal = normal;
				meshData.vertices[vertexIndex].pad = 0.0f;
			}

			if (hasIndices) {
				const GltfAccessor& indexAccessor = accessors[indexAccessorIndex];
				const uint8_t* indexData = getAccessorPointer(indexAccessor, binary);
				meshData.indices.resize(indexAccessor.count);
				for (uint32_t index = 0; index < indexAccessor.count; ++index) {
					if (indexAccessor.componentType == kGltfUnsignedByte) {
						meshData.indices[index] = indexData[index];
					} else if (indexAccessor.componentType == kGltfUnsignedShort) {
						const uint16_t* indices = reinterpret_cast<const uint16_t*>(indexData);
						meshData.indices[index] = indices[index];
					} else if (indexAccessor.componentType == kGltfUnsignedInt) {
						const uint32_t* indices = reinterpret_cast<const uint32_t*>(indexData);
						meshData.indices[index] = indices[index];
					} else {
						assert(false);
					}
				}
			} else {
				meshData.indices.resize(positionAccessor.count);
				for (uint32_t index = 0; index < positionAccessor.count; ++index) {
					meshData.indices[index] = index;
				}
			}

			if (hasJoints && hasWeights && !jointNames.empty()) {
				const GltfAccessor& jointsAccessor = accessors[jointsAccessorIndex];
				const GltfAccessor& weightsAccessor = accessors[weightsAccessorIndex];
				assert(jointsAccessor.componentType == kGltfUnsignedByte || jointsAccessor.componentType == kGltfUnsignedShort);
				assert(weightsAccessor.componentType == kGltfFloat);
				const uint8_t* jointsData = getAccessorPointer(jointsAccessor, binary);
				const uint8_t* weightsData = getAccessorPointer(weightsAccessor, binary);
				const uint32_t jointComponentSize =
					(jointsAccessor.componentType == kGltfUnsignedByte) ? sizeof(uint8_t) : sizeof(uint16_t);
				const uint32_t jointsStride = getAccessorStride(jointsAccessor, jointComponentSize, 4);
				const uint32_t weightsStride = getAccessorStride(weightsAccessor, sizeof(float), 4);

				for (uint32_t vertexIndex = 0; vertexIndex < positionAccessor.count; ++vertexIndex) {
					const uint8_t* vertexJoints = jointsData + vertexIndex * jointsStride;
					const float* vertexWeights =
						reinterpret_cast<const float*>(weightsData + vertexIndex * weightsStride);

					for (uint32_t influenceIndex = 0; influenceIndex < 4; ++influenceIndex) {
						float weight = vertexWeights[influenceIndex];
						if (weight == 0.0f) {
							continue;
						}

						uint32_t jointIndex = 0;
						if (jointsAccessor.componentType == kGltfUnsignedByte) {
							jointIndex = vertexJoints[influenceIndex];
						} else {
							const uint16_t* jointsU16 = reinterpret_cast<const uint16_t*>(vertexJoints);
							jointIndex = jointsU16[influenceIndex];
						}

						assert(jointIndex < jointNames.size());
						VertexWeightData vertexWeightData{};
						vertexWeightData.weight = weight;
						vertexWeightData.vertexIndex = globalVertexOffset + vertexIndex;
						modelData.skinClusterData[jointNames[jointIndex]]
							.vertexWeights.push_back(vertexWeightData);
					}
				}
			}

			modelData.meshes.push_back(meshData);
			globalVertexOffset += positionAccessor.count;
		}
	}

	uint32_t rootNodeIndex = ParseRootNodeIndex(jsonText);
	modelData.rootNode = ConvertNode(gltfNodes, rootNodeIndex);

	modelData.material = modelData.meshes.empty() ? materials[0] : modelData.meshes[0].material;
	return modelData;
}
void Model::InitializeVertexBuffer() {
	vertexSrvIndices_.resize(modelData_.meshes.size());
	vertexSrvHandlesGPU_.resize(modelData_.meshes.size());

	DirectXCommon* dxCommon = modelCommon_->GetDxCommon();

	vertexBuffers_.clear();
	vertexBufferViews_.clear();

	vertexBuffers_.resize(modelData_.meshes.size());
	vertexBufferViews_.resize(modelData_.meshes.size());

	for (size_t i = 0; i < modelData_.meshes.size(); ++i) {
		const auto& mesh = modelData_.meshes[i];
		const auto& vertices = mesh.vertices;

		size_t bufferSize = sizeof(VertexData) * vertices.size();

		vertexBuffers_[i] = dxCommon->CreateBufferResource(bufferSize);

		VertexData* mapped = nullptr;
		vertexBuffers_[i]->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
		std::memcpy(mapped, vertices.data(), bufferSize);
		vertexBuffers_[i]->Unmap(0, nullptr);

		vertexBufferViews_[i].BufferLocation = vertexBuffers_[i]->GetGPUVirtualAddress();
		vertexBufferViews_[i].SizeInBytes = static_cast<UINT>(bufferSize);
		vertexBufferViews_[i].StrideInBytes = sizeof(VertexData);

		// 元頂点バッファ用の SRV index を確保する
		vertexSrvIndices_[i] = modelCommon_->GetSrvManager()->Allocate();

		// 元頂点バッファ用の GPU ハンドルを保存する
		vertexSrvHandlesGPU_[i] =
			modelCommon_->GetSrvManager()->GetGPUDescriptorHandle(vertexSrvIndices_[i]);

		// 元頂点バッファを StructuredBuffer の SRV として作成する
		modelCommon_->GetSrvManager()->CreateSRVforStructuredBuffer(
			vertexSrvIndices_[i],
			vertexBuffers_[i].Get(),
			static_cast<UINT>(vertices.size()),
			sizeof(VertexData));


	}

	// ComputeShader 用に全 mesh の頂点を 1 本へ連結する
	std::vector<VertexData> combinedVertices;

	for (const auto& mesh : modelData_.meshes) {
		combinedVertices.insert(
			combinedVertices.end(),
			mesh.vertices.begin(),
			mesh.vertices.end());
	}

	// 頂点が無い場合は ComputeShader 用バッファを作らない
	if (combinedVertices.empty()) {
		return;
	}

	size_t combinedBufferSize = sizeof(VertexData) * combinedVertices.size();

	combinedVertexBuffer_ = dxCommon->CreateBufferResource(combinedBufferSize);

	VertexData* mappedCombined = nullptr;
	combinedVertexBuffer_->Map(0, nullptr, reinterpret_cast<void**>(&mappedCombined));
	std::memcpy(mappedCombined, combinedVertices.data(), combinedBufferSize);
	combinedVertexBuffer_->Unmap(0, nullptr);

	// 全頂点連結バッファ用の SRV index を確保する
	combinedVertexSrvIndex_ = modelCommon_->GetSrvManager()->Allocate();

	// 全頂点連結バッファ用の GPU ハンドルを保存する
	combinedVertexSrvHandleGPU_ =
		modelCommon_->GetSrvManager()->GetGPUDescriptorHandle(combinedVertexSrvIndex_);

	// 全頂点連結バッファを StructuredBuffer の SRV として作成する
	modelCommon_->GetSrvManager()->CreateSRVforStructuredBuffer(
		combinedVertexSrvIndex_,
		combinedVertexBuffer_.Get(),
		static_cast<UINT>(combinedVertices.size()),
		sizeof(VertexData));

}

void Model::InitializeMaterial() {
	DirectXCommon* dxCommon = modelCommon_->GetDxCommon();

	materialResource_ = dxCommon->CreateBufferResource(sizeof(Material));
	materialResource_->Map(0, nullptr, reinterpret_cast<void**>(&materialData_));

	materialData_->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
	materialData_->lightingType = static_cast<std::int32_t>(LightingType::kHalfLambert);
	materialData_->environmentCoefficient = 0.0f;
	materialData_->uvTransform = MakeIdentity4x4();
}

void Model::DrawInstanced(UINT instanceCount, const Vector4& color) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		// meshごとのマテリアル色に、Object3d側の色を掛け合わせる
		materialData_->color = MultiplyColor(mesh.material.baseColor, color);
		commandList->SetGraphicsRootConstantBufferView(
			object3dBinding::kMaterial,
			materialResource_->GetGPUVirtualAddress());

		commandList->SetGraphicsRootDescriptorTable(
			object3dBinding::kModelTexture,
			TextureManager::GetInstance()->GetSrvHandleGPU(
				mesh.material.textureFilePath));

		commandList->IASetVertexBuffers(0, 1, &vertexBufferViews_[meshIndex]);

		if (!mesh.indices.empty()) {
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				instanceCount,
				0,
				0,
				0);
		} else {
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				instanceCount,
				0,
				0);
		}
	}
}
void Model::DrawInstancedForParticle(UINT instanceCount) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		// Particle描画ではParticleCommon側でRootSignatureとTextureを設定済みなので、ここでは頂点とIndexだけを渡す
		commandList->IASetVertexBuffers(0, 1, &vertexBufferViews_[meshIndex]);

		if (!mesh.indices.empty()) {
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				instanceCount,
				0,
				0,
				0);
		} else {
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				instanceCount,
				0,
				0);
		}
	}
}
void Model::InitializeIndexBuffer() {
	DirectXCommon* dxCommon = modelCommon_->GetDxCommon();

	// mesh 数に合わせて確保する
	indexBuffers_.resize(modelData_.meshes.size());
	indexBufferViews_.resize(modelData_.meshes.size());

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		// index が無ければ何もしない
		if (mesh.indices.empty()) {
			continue;
		}

		size_t bufferSize = sizeof(uint32_t) * mesh.indices.size();

		// index buffer を作る
		indexBuffers_[meshIndex] = dxCommon->CreateBufferResource(bufferSize);

		uint32_t* mappedIndex = nullptr;

		// 書き込み先を取得する
		indexBuffers_[meshIndex]->Map(
			0,
			nullptr,
			reinterpret_cast<void**>(&mappedIndex));

		// index 配列の内容をコピーする
		std::memcpy(mappedIndex, mesh.indices.data(), bufferSize);

		// Map を閉じる
		indexBuffers_[meshIndex]->Unmap(0, nullptr);

		// index buffer view を設定する
		indexBufferViews_[meshIndex].BufferLocation =
			indexBuffers_[meshIndex]->GetGPUVirtualAddress();

		indexBufferViews_[meshIndex].SizeInBytes =
			static_cast<UINT>(bufferSize);

		indexBufferViews_[meshIndex].Format = DXGI_FORMAT_R32_UINT;
	}
}

#if 0
void Model::Draw(const D3D12_VERTEX_BUFFER_VIEW& influenceBufferView) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		// 頂点データと influence の 2 本を IA に渡す
		D3D12_VERTEX_BUFFER_VIEW vbvs[2] = {
			vertexBufferViews_[meshIndex],
			influenceBufferView
		};

		commandList->IASetVertexBuffers(0, 2, vbvs);

		if (!mesh.indices.empty()) {
			// index バッファを設定する
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);

			// index を使って描画する
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				1,
				0,
				0,
				0);
		} else {
			// index が無い場合は通常描画にフォールバックする
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				1,
				0,
				0);
		}
	}
}

void Model::DrawInstanced(UINT instanceCount, const D3D12_VERTEX_BUFFER_VIEW& influenceBufferView) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		// 頂点データと influence の 2 本を IA に渡す
		D3D12_VERTEX_BUFFER_VIEW vbvs[2] = {
			vertexBufferViews_[meshIndex],
			influenceBufferView
		};

		commandList->IASetVertexBuffers(0, 2, vbvs);

		if (!mesh.indices.empty()) {
			// index バッファを設定する
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);

			// index を使ってインスタンシング描画する
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				instanceCount,
				0,
				0,
				0);
		} else {
			// index が無い場合は通常描画にフォールバックする
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				instanceCount,
				0,
				0);
		}
	}
}

// ComputeShader で作った変形済み頂点バッファを使って描画する
#endif
void Model::BindMeshMaterial(size_t meshIndex, const Vector4& color, const MeshMaterialBuffer& meshMaterials) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();
	// meshごとのマテリアル色に、Object3d側の点滅色などを掛け合わせる
	const Vector4 meshColor = MultiplyColor(modelData_.meshes[meshIndex].material.baseColor, color);
	if (!meshMaterials.data) {
		// 呼び出し側が専用のバッファを持たない場合は、従来どおり共有のバッファを使う。
		materialData_->color = meshColor;
		commandList->SetGraphicsRootConstantBufferView(object3dBinding::kMaterial, materialResource_->GetGPUVirtualAddress());
		return;
	}
	static_assert(sizeof(Material) <= kMeshMaterialStride);
	// 照明の種類などはモデルの設定を写し、色だけをメッシュごとに変える。
	Material material = *materialData_;
	material.color = meshColor;
	std::memcpy(meshMaterials.data + meshIndex * kMeshMaterialStride, &material, sizeof(Material));
	commandList->SetGraphicsRootConstantBufferView(object3dBinding::kMaterial, meshMaterials.address + meshIndex * kMeshMaterialStride);
}

// スキニング済みのメッシュを描画し、指定の接頭辞で始まるメッシュを省く。
void Model::DrawWithSkinnedVertexBuffer(
	const D3D12_VERTEX_BUFFER_VIEW& skinnedVertexBufferView,
	const Vector4& color,
	const std::string_view& hiddenMeshPrefix,
	const MeshMaterialBuffer& meshMaterials) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();
	uint32_t baseVertexLocation = 0;

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];
		if (!hiddenMeshPrefix.empty() && mesh.name.starts_with(hiddenMeshPrefix)) {
			// 描画を省いた部品の頂点も、連結バッファのオフセットには含める。
			baseVertexLocation += static_cast<uint32_t>(mesh.vertices.size());
			continue;
		}

		BindMeshMaterial(meshIndex, color, meshMaterials);

		commandList->SetGraphicsRootDescriptorTable(
			object3dBinding::kModelTexture,
			TextureManager::GetInstance()->GetSrvHandleGPU(
				mesh.material.textureFilePath));

		commandList->IASetVertexBuffers(0, 1, &skinnedVertexBufferView);

		if (!mesh.indices.empty()) {
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				1,
				0,
				static_cast<INT>(baseVertexLocation),
				0);
		} else {
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				1,
				baseVertexLocation,
				0);
		}

		baseVertexLocation += static_cast<uint32_t>(mesh.vertices.size());
	}
}
void Model::DrawInstancedWithSkinnedVertexBuffer(
	UINT instanceCount,
	const D3D12_VERTEX_BUFFER_VIEW& skinnedVertexBufferView,
	const Vector4& color,
	const MeshMaterialBuffer& meshMaterials) {
	ID3D12GraphicsCommandList* commandList = modelCommon_->GetDxCommon()->GetCommandList();
	uint32_t baseVertexLocation = 0;

	for (size_t meshIndex = 0; meshIndex < modelData_.meshes.size(); ++meshIndex) {
		const MeshData& mesh = modelData_.meshes[meshIndex];

		BindMeshMaterial(meshIndex, color, meshMaterials);

		commandList->SetGraphicsRootDescriptorTable(
			object3dBinding::kModelTexture,
			TextureManager::GetInstance()->GetSrvHandleGPU(
				mesh.material.textureFilePath));

		commandList->IASetVertexBuffers(0, 1, &skinnedVertexBufferView);

		if (!mesh.indices.empty()) {
			commandList->IASetIndexBuffer(&indexBufferViews_[meshIndex]);
			commandList->DrawIndexedInstanced(
				static_cast<UINT>(mesh.indices.size()),
				instanceCount,
				0,
				static_cast<INT>(baseVertexLocation),
				0);
		} else {
			commandList->DrawInstanced(
				static_cast<UINT>(mesh.vertices.size()),
				instanceCount,
				baseVertexLocation,
				0);
		}

		baseVertexLocation += static_cast<uint32_t>(mesh.vertices.size());
	}
}

} // cg2Engine 名前空間の終わり
