#pragma once

#include <windows.h>
#include <wrl/client.h>

#include <cwchar>

namespace wkak {

template <typename T>
using ComPtr = Microsoft::WRL::ComPtr<T>;

inline bool CheckHr(HRESULT hr, const wchar_t* context = nullptr) noexcept {
    if (SUCCEEDED(hr)) {
        return true;
    }
#if !defined(NDEBUG)
    wchar_t buf[256]{};
    swprintf_s(buf, L"[WoKak] HRESULT 0x%08lX failed at %s\n", static_cast<unsigned long>(hr),
               context ? context : L"<unknown>");
    OutputDebugStringW(buf);
#else
    (void)context;
#endif
    return false;
}

}  // namespace wkak