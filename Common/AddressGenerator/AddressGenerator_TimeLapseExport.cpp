#include"AddressGenerator.h"
#include "TimeLapseExportSignatures.h"

#include <cstring>

void AddressGenerator::PushTimeLapseExportAddr()
{
	Log("Start Find TimeLapseExport Addresses...");
	{

		uint8_t timeLapseExportFuncFeature[] = {
		0x48 ,0x89  ,0x5C  ,0x24  ,0x18
			 ,0x48  ,0x89  ,0x7C  ,0x24  ,0x20
			,0x55
			,0x48 ,0x8D ,0xAC ,0x24 ,0x30 ,0xFD ,0xFF ,0xFF
			,0x48 ,0x81 ,0xEC ,0xD0 ,0x03 ,0x00 ,0x00
			,0x48 ,0x8B ,0x05  ,BYTEWILDCARD, BYTEWILDCARD,BYTEWILDCARD,BYTEWILDCARD
			,0x48 ,0x33 ,0xC4
			,0x48 ,0x89 ,0x85 ,0xC8 ,0x02 ,0x00 ,0x00
			,0x48 ,0x8B ,0xDA
			,0x48 ,0x8B ,0xF9
			,0x48 ,0x89 ,0x54 ,0x24 ,0x50
			,0x48 ,0x83 ,0x3A ,0x00

		//48 ,89  ,5C  ,24  ,18
		//	 ,48  ,89  ,7C  ,24  ,20
		//	,55
		//	,48 ,8D ,AC ,24 ,30 ,FD ,FF ,FF
		//	,48 ,81 ,EC ,D0 ,03 ,00 ,00
		//	,48 ,8B ,05  ,??, ??,??,??
		//	,48 ,33 ,C4
		//	,48 ,89 ,85 ,C8 ,02 ,00 ,00
		//	,48 ,8B ,DA
		//	,48 ,8B ,F9
		//	,48 ,89 ,54 ,24 ,50
		//	,48 ,83 ,3A ,00
		};





		bool success = false;
		for (size_t i = 0; i + sizeof(timeLapseExportFuncFeature) <= _codeMemSize; i++)
		{
			if (_MatchFeatureCode(_codeMem + i, timeLapseExportFuncFeature, sizeof(timeLapseExportFuncFeature)))
			{
				Log("TimeLapseExport Func Finded.");
				addrJson["CspAddressRVA"]["TimeLapseExport_Func"] = _VA + i;
				success = true;
				break;
			}
		}
		//未找到时，使用函数调用特征
		if (!success)
		{

			uint8_t timeLapseExportFuncCallFeature[] = {
			0x44,0x3B,0xF8,0x75,0x2E,0x0F,0x28,0x44,0x24,BYTEWILDCARD,0x66,0x0F,0x7F,0x45,BYTEWILDCARD,
			0x66,0x0F,0x73,0xD8,0x08,0x66,0x48,0x0F,0x7E,0xC1,0x48,0x85,0xC9,0x74,
			0x07,0x8B,0xC6,0xF0,0x0F,0xC1,0x41,0x08,0x48,0x8D,0x55,BYTEWILDCARD,0x49,0x8B,0xCE,
			0xE8
			};
			for (size_t i = 0; i + sizeof(timeLapseExportFuncCallFeature) + 4 <= _codeMemSize; i++)
			{
				if (_MatchFeatureCode(_codeMem + i, timeLapseExportFuncCallFeature, sizeof(timeLapseExportFuncCallFeature)))
				{
					//此代码最后的E8后即是调用地址
					int32_t off;
					std::memcpy(&off, _codeMem + i + sizeof(timeLapseExportFuncCallFeature), sizeof(off));
					Log("TimeLapseExport Func Finded.");
					addrJson["CspAddressRVA"]["TimeLapseExport_Func"] = _VA + i + sizeof(timeLapseExportFuncCallFeature) + 4 + off;
					success = true;
					break;
				}
			}



		}

		if (!success)
			LogError( "TimeLapseExport Func Not Found!");
	}

    const auto relativeCallTarget = [&](size_t call) {
        int32_t displacement;
        std::memcpy(&displacement, _codeMem + call + 1, sizeof(displacement));
        return static_cast<int64_t>(call) + 5 + displacement;
    };
    const auto uniqueMatch = [&](const uint8_t* pattern, size_t size) {
        size_t match = _codeMemSize;
        for (size_t i = 0; i + size <= _codeMemSize; ++i)
        {
            if (!_MatchFeatureCode(_codeMem + i, pattern, size))
                continue;
            if (match != _codeMemSize)
                return _codeMemSize;
            match = i;
        }
        return match;
    };

    constexpr uint8_t engageDuration[] = {
        0x48, 0x8d, 0x8f, 0x90, 0, 0, 0, 0x48, 0x8d, 0x55, 0xe0,
        0x80, 0xbf, 0x88, 0, 0, 0, 0, 0x74, 0x07,
        0xe8, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD,
        0xeb, 0x0c, 0xe8, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD,
        0xc6, 0x87, 0x88, 0, 0, 0, 0x01
    };
    constexpr uint8_t copyDuration[] = {
        0x48, 0x8d, 0x05, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD,
        0x48, 0x89, 0x01, 0x48, 0x8b, 0x42, 0x08, 0x48, 0x89, 0x41, 0x08,
        0x48, 0x8b, 0xc1, 0xc3
    };
    auto& entries = addrJson["CspAddressRVA"];
    const auto duration = uniqueMatch(engageDuration, sizeof(engageDuration));
    if (duration != _codeMemSize)
    {
        const auto copy = relativeCallTarget(duration + 27);
        if (copy >= 0 && static_cast<uint64_t>(copy) + sizeof(copyDuration) <= _codeMemSize &&
            _MatchFeatureCode(_codeMem + copy, copyDuration, sizeof(copyDuration)))
        {
            entries["TimeLapseExport_DurationCopy"] = _VA + static_cast<uint64_t>(copy);
            Log("TimeLapseExport duration constructor found.");
        }
    }
    if (!entries.isMember("TimeLapseExport_DurationCopy"))
        LogError("TimeLapseExport duration constructor not found.");

    constexpr uint8_t writerArguments[] = {
        0x0f, 0x28, 0xdf, 0x4c, 0x8d, 0x85, BYTEWILDCARD, BYTEWILDCARD, 0, 0
    };
    constexpr uint8_t cspWriterCall[] = {
        0x48, 0x8d, 0x95, BYTEWILDCARD, BYTEWILDCARD, 0, 0, 0x48, 0x8d, 0x4d, 0xc0, 0xe8
    };
    constexpr uint8_t udmWriterCall[] = {
        0x48, 0x8b, 0xd0, 0x48, 0x8d, 0x4d, 0xa0, 0xe8
    };
    size_t writerReturns[2]{};
    size_t writerCount = 0;
    int64_t writerTarget = -1;
    for (size_t i = 0; i + sizeof(writerArguments) + sizeof(cspWriterCall) + 4 <= _codeMemSize; ++i)
    {
        if (!_MatchFeatureCode(_codeMem + i, writerArguments, sizeof(writerArguments)))
            continue;
        const auto argsEnd = i + sizeof(writerArguments);
        size_t call;
        if (_MatchFeatureCode(_codeMem + argsEnd, cspWriterCall, sizeof(cspWriterCall)))
            call = argsEnd + sizeof(cspWriterCall) - 1;
        else if (_MatchFeatureCode(_codeMem + argsEnd, udmWriterCall, sizeof(udmWriterCall)))
            call = argsEnd + sizeof(udmWriterCall) - 1;
        else
            continue;

        const auto target = relativeCallTarget(call);
        if (writerCount >= 2 || target < 0 || static_cast<uint64_t>(target) >= _codeMemSize ||
            (writerCount && target != writerTarget))
        {
            writerCount = 0;
            break;
        }
        writerTarget = target;
        writerReturns[writerCount++] = call + 5;
    }

    using TimeLapseExportSignatures::addStream;
    const auto stream = uniqueMatch(addStream, sizeof(addStream));
    if (stream == _codeMemSize || !writerCount)
    {
        LogError("TimeLapseExport H.264 stream or writer callers not found.");
        return;
    }
    entries["TimeLapseExport_AddStream"] = _VA + stream;
    entries["TimeLapseExport_WriterReturn"] = _VA + writerReturns[0];
    if (writerCount == 2)
        entries["TimeLapseExport_WriterReturnAlt"] = _VA + writerReturns[1];
    Log("TimeLapseExport H.264 stream and writer callers found.");
}
