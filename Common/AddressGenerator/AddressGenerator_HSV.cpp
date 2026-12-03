#include"AddressGenerator.h"



void AddressGenerator::_PushHsvAddr()
{
	Log("Start Find HSV Addresses...");

	//?? ?? ?? ?? ?? ?? 83 BB E8 00 00 00 00 74 1B C7 83 E8 00 00 00 00 00 00 00 48 8D 8B F8 00 00 00 BA E8 03 00 00 E8 ?? ?? ?? ?? 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 8B D0
	uint8_t hsvSkipFeature[] =
	{ 0xCC, 0xCC,0xCC,0xCC,0xCC,0xCC,
	0x83 ,0xBB ,0xE8 ,0x00 ,0x00 ,0x00 ,0x00 ,0x74 ,0x1B
	,0xC7 ,0x83 ,0xE8 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x00 ,0x48
	,0x8D ,0x8B ,0xF8 ,0x00 ,0x00 ,0x00 ,0xBA ,0xE8 ,0x03 ,0x00 ,0x00
	,0xE8 ,0xCC,0xCC,0xCC,0xCC ,0x48 ,0x8D ,0x0D ,0xCC,0xCC,0xCC,0xCC ,0xE8 ,0xCC,0xCC,0xCC,0xCC ,0x8B ,0xD0 };

	


	bool success = false;
    for (size_t i = 0; i + sizeof(hsvSkipFeature) <= _codeMemSize; i++)
    {
        if (_MatchFeatureCode(_codeMem + i, hsvSkipFeature, sizeof(hsvSkipFeature)))
        {
			Log("HSV Skip Addr Finded.");
			addrJson["CspAddressRVA"]["HSV_SkipTimer"]=_VA+i;
			success = true;
            break;
        }
    }
    if (!success)
    {
        // The six-byte conditional branch and the preview members are shared
        // by both layouts. The aligned version pads the following event call.
        constexpr uint8_t alignedTimer[] = {
            0x0f, 0x8d, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, 0x83, 0xbb, 0xe8, 0x00, 0x00, 0x00,
            0x00, 0x74, 0x1f, 0xc7, 0x83, 0xe8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x48, 0x8d, 0x8b, 0xf8, 0x00, 0x00, 0x00, 0xba, 0xe8, 0x03, 0x00,
            0x00, 0xe8, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, 0x0f, 0x1f, 0x40, 0x00, 0x48, 0x8d,
            0x0d, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, 0xe8, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, BYTEWILDCARD, 0x8b, 0xd0
        };
        const auto site = FindUnique(alignedTimer);
        if (site != _codeMemSize)
        {
            addrJson["CspAddressRVA"]["HSV_SkipTimer"] = _VA + static_cast<uint32_t>(site);
            Log("HSV preview timer found with aligned event dispatch.");
        }
        else
            LogError("HSV Skip Addr Not Found!");
    }









}
