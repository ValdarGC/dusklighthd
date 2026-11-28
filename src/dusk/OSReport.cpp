#include <cstring>
#include <memory>

#include <borealis/log.hpp>
#include "dusk/os.h"
#include "os_report.h"

static constexpr borealis::Log Log{"dusk::osReport"};

#if _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
// Call stack of a panic (module + RVA per frame, same format as the crash report).
static void logPanicBacktrace() {
    void* frames[32];
    const USHORT n = CaptureStackBackTrace(1, 32, frames, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        HMODULE mod = nullptr;
        char name[MAX_PATH] = "?";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               static_cast<LPCSTR>(frames[i]), &mod)) {
            GetModuleFileNameA(mod, name, MAX_PATH);
        }
        const char* base = strrchr(name, '\\');
        Log.error("panic #{:02} rva=0x{:x} {}", i,
                  reinterpret_cast<uintptr_t>(frames[i]) - reinterpret_cast<uintptr_t>(mod),
                  base != nullptr ? base + 1 : name);
    }
}
#endif

bool dusk::OSReportReallyForceEnable = false;

u8 __OSReport_disable;

void OSReportDisable() {
    __OSReport_disable = true;
}

void OSReportEnable() {
    __OSReport_disable = false;
}

static bool checkEnabled() {
    return !__OSReport_disable || dusk::OSReportReallyForceEnable;
}

#ifndef va_copy
#define va_copy(d, s) ((d) = (s))
#endif

static std::string FormatToString(const char* msg, va_list list) {
    size_t size = (strlen(msg) * 2) + 50;
    std::string str;
    va_list ap;
    int attempts = 0;
    while (true) {
        str.resize(size);
        va_copy(ap, list);
        int n = vsnprintf(str.data(), size, msg, ap);
        va_end(ap);
        if (n > -1 && n < size) { 
            str.resize(n);
            break;
        }
        
        ++attempts;
        if (attempts >= 3) {
            if (n == -1) {
                str.clear();
            }
            break;
        }
        if (n > -1) {
            size = n + 1;
        } else {
            size *= 2;
        }
    }

    while (!str.empty() && str[str.size()-1] == '\n') {
        str.pop_back();
    }

    return str;
}

void OSReport(const char* fmt, ...) {
    if (!checkEnabled()) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    const auto str = FormatToString(fmt, args);
    va_end(args);

    Log.info("{}", str);
}

void OSPanic(const char* file, int line, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const auto str = FormatToString(fmt, args);
    va_end(args);

#if _WIN32
    Log.error("[{}:{}] {}", file, line, str);
    logPanicBacktrace();
#endif
    Log.fatal("[{}:{}] {}", file, line, str);
}

void OSReport_Error(const char* fmt, ...) {
    if (!checkEnabled()) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    const auto str = FormatToString(fmt, args);
    va_end(args);

    Log.error("{}", str);
}

void OSReport_FatalError(const char* fmt, ...) {
    if (!checkEnabled()) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    const auto str = FormatToString(fmt, args);
    va_end(args);

    Log.fatal("{}", str);
}

void OSReport_Warning(const char* fmt, ...) {
    if (!checkEnabled()) {
        return;
    }

    va_list args;
    va_start(args, fmt);
    const auto str = FormatToString(fmt, args);
    va_end(args);

    Log.warn("{}", str);
}

void OSReport_System(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    OSVAttention(fmt, args);
    va_end(args);
}

void OSVAttention(const char* fmt, va_list args) {
    if (!checkEnabled()) {
        return;
    }

    const auto str = FormatToString(fmt, args);

    Log.info("{}", str);
}

void OSAttention(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    OSVAttention(fmt, args);
    va_end(args);
}
