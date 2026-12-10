#include "Logger.h"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace cg2Engine {

namespace logger {
    void Log(const std::string& message) {
        OutputDebugStringA(message.c_str());
        OutputDebugStringA("\n");
    }
}

} // cg2Engine 名前空間の終わり
