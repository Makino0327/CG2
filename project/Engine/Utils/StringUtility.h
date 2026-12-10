#pragma once
#include <string>

namespace cg2Engine {

namespace stringUtility {
	// stringをwstirngに変換する
	std::wstring ConvertString(const std::string& str);

	// wstringをstringに変換する
	std::string ConvertString(const std::wstring& str);
}

} // cg2Engine 名前空間の終わり
