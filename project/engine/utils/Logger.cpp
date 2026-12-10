#include "Logger.h"
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace CG2Engine {

namespace Logger
{
    void Log(const std::string& message)
    {
        OutputDebugStringA(message.c_str());
        OutputDebugStringA("\n");
    }
}

} // CG2Engine 名前空間の終わり
