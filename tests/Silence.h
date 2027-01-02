#pragma once

#include <cstring>

#include <windows.h>

// The sounds of Windows are heard by whoever works on this computer, even if they come from a hidden desktop. Tests
// keep them quiet and compare them with what they expect: an answer to input that is not accepted, and nothing else.

namespace nppthemes::testing {

/// While it lives, neither MessageBeep nor a message box of this process makes a sound. `heard` is called instead.
class Silence {
  public:
    explicit Silence(void (*heard)(UINT kind)) : place_(importOfUser32("NtUserMessageBeep")) {
        listener_ = heard;
        if (place_ != nullptr) {
            original_ = replace(reinterpret_cast<ULONG_PTR>(&beep));
        }
    }
    ~Silence() {
        if (place_ != nullptr) {
            replace(original_);
        }
    }
    Silence(const Silence&) = delete;
    Silence& operator=(const Silence&) = delete;

  private:
    static BOOL WINAPI beep(UINT kind) {
        listener_(kind);
        return TRUE;
    }

    /// Where user32.dll keeps the address of a function that it gets from another file.
    [[nodiscard]] static ULONG_PTR* importOfUser32(const char* name) {
        auto* base = reinterpret_cast<BYTE*>(::GetModuleHandleW(L"user32.dll"));
        const auto* headers =
            reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const auto& imports = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        const auto* file = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress);
        for (; file->Name != 0; ++file) {
            const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + file->OriginalFirstThunk);
            auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA*>(base + file->FirstThunk);
            for (; names->u1.AddressOfData != 0; ++names, ++addresses) {
                if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) &&
                    std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name,
                                name) == 0) {
                    return reinterpret_cast<ULONG_PTR*>(&addresses->u1.Function);
                }
            }
        }
        return nullptr;
    }

    ULONG_PTR replace(ULONG_PTR address) const {
        DWORD protection = 0;
        ::VirtualProtect(place_, sizeof(*place_), PAGE_READWRITE, &protection);
        const ULONG_PTR before = *place_;
        *place_ = address;
        ::VirtualProtect(place_, sizeof(*place_), protection, &protection);
        return before;
    }

    static inline void (*listener_)(UINT kind){};
    ULONG_PTR* place_{};
    ULONG_PTR original_{};
};

} // namespace nppthemes::testing
