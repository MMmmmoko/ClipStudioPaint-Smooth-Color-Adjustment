#include<Windows.h>


#include "CSPMOD.h"
#include"AddressTable.h"
#include"CustomAdjustmentLayer.h"
#include"FreeTransform.h"
#include"LevelsPreview.h"
#include "SimplifyLayerPalette.h"

#include"TA_HSV.h"
#include"TA_ColorBalance.h"
#include"TA_ToneCurve.h"
#include"TimeLapseExport.h"
#include"CspData.h"
#include"LayerObject.h"
#include"CSPHelper.h"
#ifdef CSPMOD_PRIVATE
#include "DUI/Dialog/ColWheelWnd.h"
#include "PrivateFeatures.h"
#endif

#include <array>
#include <limits>
#include"duilib/third_party/libudis86/udis86.h"
#include"DUI/CatDuiThread.h"

#include"AppSettings.h"
#include "UpdateCheck.h"

void CSPMOD::OnAttachCSP( uintptr_t moduleHandle)
{
	SDL_Log("OnAttachCSP");
	//abort();
	//SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "CSPMOD Error", "No Version Info in CSPAddressTable.json", nullptr);



	//获取基址
	baseAttr = (uintptr_t)GetModuleHandle(NULL);
	_moduleHandle = moduleHandle;


    if (!AddressTable::LoadOrBuild())
        return;

    SDL_SetHintWithPriority(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1", SDL_HINT_OVERRIDE);
	bool initResult=SDL_Init(SDL_INIT_VIDEO);
	ASSERT(initResult &&"SDL Video Init Failed!");

	//38CAC74
	//测试UDM的代码
//#if 1
//	uint8_t skipUDMDEBUG[] = {0xB8,0x00,0x00 ,0x00 ,0x00 ,0x90};
//	void* targetPos= (void*)(baseAttr + 0x170A79);
//	CSPMOD::CodePatch(targetPos, skipUDMDEBUG,sizeof(skipUDMDEBUG));
//#endif

	UIMainThread::Start();

	//设置好GetRsp函数
	static uint8_t GetRspCode[4] = { 0x48,0x89,0xe0,0xc3 };//mov rax,rsp; ret

	GetRsp= (uintptr_t(*)())(void*)GetRspCode;
	{
		DWORD oldProtect;
		VirtualProtect(GetRspCode, sizeof(GetRspCode), PAGE_EXECUTE_READWRITE, &oldProtect);
	}


	CSPHelper::Init();
	CspData::Init();
	LayerObject::Init();
	CustomAdjustmentLayer::InstallHelperCommand();
	TA_HSV::Init();
	TA_ColorBalance::Init();
	TA_ToneCurve::Init();
	LevelsPreview::Install();
#ifdef CSPMOD_PRIVATE
	RegisterPrivateAdjustments();
#endif
	CustomAdjustmentLayer::Install();
	TimeLapseExport_hook::Init();
	FreeTransform::Install();
	SimplifyLayerPalette::Install();


	//加载设置项
	AppSettings::GetIns().Load();
#ifdef CSPMOD_PRIVATE
	ui::GlobalManager::Instance().Thread().PostTask(ui::kThreadUI, CSPHelper::LoadLicenseAtStartup);
#endif
	UpdateCheck::Start();







}
void CSPMOD::OnMainWindowStart()
{
#ifdef CSPMOD_PRIVATE
	CSPHelper::LoadLicenseAtStartup();
	//一些主窗口运行后的启动项
	if (AppSettings::GetColorWheelOpenWhenStart())
	{
		ColWheelWnd::ShowForm();
	}
#endif
}

void CSPMOD::CodePatch(void* targetAddr, void* data, size_t datasize)
{
	DWORD oldProtect;
	VirtualProtect(targetAddr, datasize, PAGE_EXECUTE_READWRITE, &oldProtect);
	memcpy(targetAddr, data, datasize);
	VirtualProtect(targetAddr, datasize, oldProtect, &oldProtect);
}







// 检查是否是 jmp rel32 指令（E9 + 偏移）
static bool is_jmp_rel32(uint8_t* addr) {
	return addr[0] == 0xE9;
}

// 检查是否是 jmp [rip+imm32]（FF 25 + imm32）
static bool is_jmp_rip(uint8_t* addr) {
	return addr[0] == 0xFF && addr[1] == 0x25;
}

// 获取 jmp rel32 的目标地址
static void* resolve_rel32(uint8_t* addr) {
	int32_t rel = *(int32_t*)(addr + 1);
	return addr + 5 + rel;
}

// 获取 jmp [rip+imm32] 的目标地址
static void* resolve_indirect(uint8_t* addr) {
	int32_t rel = *(int32_t*)(addr + 2);
	uint64_t* target_ptr = (uint64_t*)(addr + 6 + rel);  // 6 字节指令长度 + 相对偏移
	return (void*)(*target_ptr);
}


// 使用libudis86计算指令长度
struct HookRelocation
{
    size_t offset;
    size_t instructionEnd;
    uint8_t width;
    bool branch;
};

static size_t ReadHookPrologue(const void* address, size_t minLength,
    std::array<HookRelocation, 16>& relocations, size_t& relocationCount)
{
    if (!address)
        return 0;

    ud_t decoder;
    ud_init(&decoder);
    ud_set_mode(&decoder, 64);
    ud_set_syntax(&decoder, UD_SYN_INTEL);
    ud_set_input_buffer(&decoder, static_cast<const uint8_t*>(address), 32);

    size_t length = 0;
    while (length < minLength)
    {
        const size_t instruction = ud_disassemble(&decoder);
        if (!instruction || ud_insn_mnemonic(&decoder) == UD_Iinvalid)
            return 0;
        length += instruction;
        size_t trailingImmediate = 0;
        for (unsigned index = 0; const auto* operand = ud_insn_opr(&decoder, index); ++index)
            if (operand->type == UD_OP_IMM)
                trailingImmediate += operand->size / 8;
        for (unsigned index = 0; const auto* operand = ud_insn_opr(&decoder, index); ++index)
        {
            const bool branch = operand->type == UD_OP_JIMM;
            const bool ripMemory = operand->type == UD_OP_MEM && operand->base == UD_R_RIP;
            if (!branch && !ripMemory)
                continue;
            const auto width = static_cast<uint8_t>((branch ? operand->size : operand->offset) / 8);
            if ((width != 1 && width != 4) || width + trailingImmediate > instruction ||
                relocationCount == relocations.size())
                return 0;
            relocations[relocationCount++] = {length - width - trailingImmediate, length, width, branch};
        }
    }
    return length;
}

static uint8_t* AllocateHookTrampoline(const uint8_t* target, size_t size, int64_t low, int64_t high)
{
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    low = (std::max)(low, reinterpret_cast<int64_t>(system.lpMinimumApplicationAddress));
    high = (std::min)(high, reinterpret_cast<int64_t>(system.lpMaximumApplicationAddress) - static_cast<int64_t>(size));
    if (low > high)
        return nullptr;

    const uintptr_t alignment = system.dwAllocationGranularity;
    const auto search = [alignment, size](uintptr_t first, uintptr_t last) -> uint8_t* {
        for (auto address = first; address <= last;)
        {
            MEMORY_BASIC_INFORMATION region{};
            if (!VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region)))
                break;
            const auto end = reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
            const auto aligned = (address + alignment - 1) & ~(alignment - 1);
            if (region.State == MEM_FREE && aligned <= last && aligned < end && end - aligned >= size)
                if (auto* memory = VirtualAlloc(reinterpret_cast<void*>(aligned), size,
                    MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE))
                    return static_cast<uint8_t*>(memory);
            if (end <= address)
                break;
            address = end;
        }
        return nullptr;
    };
    const auto origin = reinterpret_cast<int64_t>(target);
    if (origin <= high)
        if (auto* memory = search(static_cast<uintptr_t>((std::max)(origin, low)), static_cast<uintptr_t>(high)))
            return memory;
    if (low < origin)
        return search(static_cast<uintptr_t>(low), static_cast<uintptr_t>((std::min)(origin - 1, high)));
    return nullptr;
}

typedef uint8_t _2byteCode[2];
typedef uint8_t _3byteCode[3];
static _2byteCode MovCode[CSPMOD::_HOOKREG_COUNT] = {
	{0x48 ,0xB8},
	{0x48 ,0xBB},
	{0x48 ,0xB9},
	{0x48 ,0xBA},
	{0x48 ,0xBE},
	{0x48 ,0xBF},

	{0x49 ,0xB8},
	{0x49 ,0xB9},
	{0x49 ,0xBA},
	{0x49 ,0xBB},
	{0x49 ,0xBC},
	{0x49 ,0xBD},
	{0x49 ,0xBE},
	{0x49 ,0xBF}
};
static _3byteCode JmpCode[CSPMOD::_HOOKREG_COUNT] = {
	{0xFF ,0xE0,0x90},
	{0xFF ,0xE3,0x90},
	{0xFF ,0xE1,0x90},
	{0xFF ,0xE2,0x90},
	{0xFF ,0xE6,0x90},
	{0xFF ,0xE7,0x90},

	{0x41 ,0xFF,0xE0},
	{0x41 ,0xFF,0xE1},
	{0x41 ,0xFF,0xE2},
	{0x41 ,0xFF,0xE3},
	{0x41 ,0xFF,0xE4},
	{0x41 ,0xFF,0xE5},
	{0x41 ,0xFF,0xE6},
	{0x41 ,0xFF,0xE7}
};


bool CSPMOD::Hook(void* targetFuncAddr, void* myFunc, void** out_origfunc, _HOOKREG reg)
{
    if (!targetFuncAddr || !myFunc || !out_origfunc || reg < 0 || reg >= _HOOKREG_COUNT)
        return false;

    auto* target = static_cast<uint8_t*>(targetFuncAddr);
    if (is_jmp_rel32(target))
        target = static_cast<uint8_t*>(resolve_rel32(target));
    else if (is_jmp_rip(target))
        target = static_cast<uint8_t*>(resolve_indirect(target));

    const size_t jumpSize = reg >= _HOOKREG_R8 ? 13 : 12;
    std::array<HookRelocation, 16> relocations{};
    size_t relocationCount = 0;
    const size_t savedSize = ReadHookPrologue(target, jumpSize, relocations, relocationCount);
    uint8_t replacement[48];
    if (savedSize < jumpSize || savedSize > sizeof(replacement))
        return false;

    const auto writeJump = [reg, jumpSize](uint8_t* code, const void* destination) {
        memcpy(code, MovCode[reg], 2);
        memcpy(code + 2, &destination, sizeof(destination));
        memcpy(code + 10, JmpCode[reg], jumpSize - 10);
    };

    // Intersect the reach of all external rel32 references. Internal branch
    // offsets still point at the copied instructions and need no adjustment.
    std::array<int32_t, 16> displacements{};
    int64_t low = (std::numeric_limits<int64_t>::min)();
    int64_t high = (std::numeric_limits<int64_t>::max)();
    const auto origin = reinterpret_cast<int64_t>(target);
    bool needsNearbyMemory = false;
    for (size_t index = 0; index < relocationCount; ++index)
    {
        auto& relocation = relocations[index];
        auto& displacement = displacements[index];
        if (relocation.width == 1)
            displacement = static_cast<int8_t>(target[relocation.offset]);
        else
            memcpy(&displacement, target + relocation.offset, sizeof(displacement));
        const auto destination = static_cast<int64_t>(relocation.instructionEnd) + displacement;
        if (relocation.branch && destination >= 0 && destination < static_cast<int64_t>(savedSize))
        {
            relocation.width = 0;
            continue;
        }
        if (relocation.width != 4)
            return false;
        needsNearbyMemory = true;
        low = (std::max)(low, origin + displacement - (std::numeric_limits<int32_t>::max)());
        high = (std::min)(high, origin + displacement - (std::numeric_limits<int32_t>::min)());
    }
    const auto trampolineSize = savedSize + jumpSize;
    auto* trampoline = needsNearbyMemory ? AllocateHookTrampoline(target, trampolineSize, low, high) :
        static_cast<uint8_t*>(VirtualAlloc(nullptr, trampolineSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!trampoline)
        return false;
    memcpy(trampoline, target, savedSize);
    for (size_t index = 0; index < relocationCount; ++index)
    {
        const auto& relocation = relocations[index];
        if (relocation.width == 4)
        {
            const auto adjusted = static_cast<int32_t>(origin - reinterpret_cast<int64_t>(trampoline) + displacements[index]);
            memcpy(trampoline + relocation.offset, &adjusted, sizeof(adjusted));
        }
    }
    writeJump(trampoline + savedSize, target + savedSize);

    DWORD oldProtection = 0;
    if (!VirtualProtect(trampoline, savedSize + jumpSize, PAGE_EXECUTE_READ, &oldProtection) ||
        !FlushInstructionCache(GetCurrentProcess(), trampoline, savedSize + jumpSize) ||
        !VirtualProtect(target, savedSize, PAGE_EXECUTE_READWRITE, &oldProtection))
    {
        VirtualFree(trampoline, 0, MEM_RELEASE);
        return false;
    }

    writeJump(replacement, myFunc);
    memset(replacement + jumpSize, 0x90, savedSize - jumpSize);
    *out_origfunc = trampoline;
    memcpy(target, replacement, savedSize);
    FlushInstructionCache(GetCurrentProcess(), target, savedSize);
    DWORD ignored = 0;
    VirtualProtect(target, savedSize, oldProtection, &ignored);
    return true;
}
