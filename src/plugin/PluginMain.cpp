#include <windows.h>

#include "PluginInterface.h"
#include "plugin/App.h"

// The functions Notepad++ looks for in a plugin.

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        ::DisableThreadLibraryCalls(module);
        nppthemes::app().setModule(module);
    }
    return TRUE;
}

extern "C" __declspec(dllexport) void setInfo(NppData data) {
    nppthemes::app().attach(data);
}

extern "C" __declspec(dllexport) const wchar_t* getName() {
    return L"Dark Mode && Custom Themes"; // for a menu, where a single & marks the access key
}

extern "C" __declspec(dllexport) FuncItem* getFuncsArray(int* count) {
    return nppthemes::app().commands(count);
}

extern "C" __declspec(dllexport) void beNotified(SCNotification* notification) {
    nppthemes::app().onNotification(*notification);
}

extern "C" __declspec(dllexport) LRESULT messageProc(UINT, WPARAM, LPARAM) {
    return TRUE;
}

extern "C" __declspec(dllexport) BOOL isUnicode() {
    return TRUE;
}
