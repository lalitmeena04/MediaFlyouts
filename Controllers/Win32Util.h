#pragma once

#include <windows.h>
#include <objbase.h>

#include <memory>

#include <QRect>

namespace mf {

inline QRect windowRect(HWND hwnd) {
    if(!hwnd)
        return {};
    RECT rect{};
    if(!GetWindowRect(hwnd, &rect))
        return {};
    return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

inline bool windowIsAbove(HWND candidate, HWND window) {
    if(!candidate || !window || candidate == window)
        return false;
    for(HWND above = GetWindow(window, GW_HWNDPREV); above; above = GetWindow(above, GW_HWNDPREV)) {
        if(above == candidate)
            return true;
    }
    return false;
}

template<typename T>
struct ComRelease {
    void operator()(T* pointer) const {
        if(pointer)
            pointer->Release();
    }
};

template<typename T>
using ComPtr = std::unique_ptr<T, ComRelease<T>>;

template<typename T>
ComPtr<T> comCreate(REFCLSID classId, DWORD context = CLSCTX_INPROC_SERVER) {
    T* pointer = nullptr;
    if(FAILED(CoCreateInstance(classId, nullptr, context, __uuidof(T), reinterpret_cast<void**>(&pointer))))
        return {};
    return ComPtr<T>(pointer);
}

class ScopedHandle {
    public:
        explicit ScopedHandle(HANDLE handle = INVALID_HANDLE_VALUE) : m_handle(handle) {}
        ~ScopedHandle() {
            if(valid())
                CloseHandle(m_handle);
        }

        ScopedHandle(const ScopedHandle&) = delete;
        ScopedHandle& operator=(const ScopedHandle&) = delete;

        HANDLE get() const {
            return m_handle;
        }
        bool valid() const {
            return m_handle && m_handle != INVALID_HANDLE_VALUE;
        }

    private:
        HANDLE m_handle;
};

} // namespace mf
