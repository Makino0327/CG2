#pragma once
#include <cstdint>
#include <vector>
#include <string>

// マップチップの種類
enum class MapChipType {
    kEmpty = 0, // 何もなし（0）
    kBlock = 1  // ブロック（1）
};

class MapChipField {
public:
    // CSV から読み込む
    bool LoadFromCsv(const std::string& filePath);

    // マップサイズ
    std::int32_t GetWidth() const { return width_; }   // x方向のタイル数
    std::int32_t GetHeight() const { return height_; }  // y方向のタイル数

    // (x, y) のチップを取得（範囲外は Empty 扱い）
    MapChipType GetChip(std::int32_t x, std::int32_t y) const;

private:
    // tiles_[y][x] でアクセスする
    std::vector<std::vector<std::int32_t>> tiles_;
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
};
