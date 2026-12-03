#pragma once

#include <cstdint>
#include <iosfwd>

namespace Json { class Value; }

class TA_ToneCurve
{
public:
    static bool Locate(const uint8_t* image, uint32_t imageSize, uint32_t textRva, uint32_t textSize,
        uint32_t unwindRva, uint32_t unwindSize, uint32_t dataRva, uint32_t dataSize,
        Json::Value& table, std::ostream& log);
    static void Init();
    static bool Available();
    static void Enable();
    static void Disable();
    static bool IsEnabled();
};
