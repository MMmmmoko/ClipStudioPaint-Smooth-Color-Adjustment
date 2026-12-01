#pragma once
#include <atomic>
#include <cstdint>



class TimeLapseExport_hook
{
public:
	static void Init();

	static int64_t Hook_TimeLapseExport(uintptr_t arg0, uintptr_t arg1);
	static inline int64_t(*orig_TimeLapseExport)(uintptr_t arg0, uintptr_t arg1) = NULL;

	static bool Available() { return isAvailable; };
	static void Enable();
	static void Disable();
	static bool IsEnabled() { return isEnabled.load(std::memory_order_relaxed); }


private:
	static inline bool isAvailable = false;
	static inline std::atomic_bool isEnabled{ false };
};

