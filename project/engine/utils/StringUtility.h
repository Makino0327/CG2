#pragma once
#include <string>

namespace CG2Engine {

namespace StringUtility
{
	// stringをwstirngに変換する
	std::wstring ConvertString(const std::string& str);

	// wstringをstringに変換する
	std::string ConvertString(const std::wstring& str);
}

} // CG2Engine 名前空間の終わり
