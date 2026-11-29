#include <algorithm>
#include <atomic>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <string>
#include <vector>

#include <ctime>
#include <cstring>

#include "mino/core/system/system.hpp"

#ifdef _WIN32
#   ifndef WIN32_LEAN_AND_MEAN
#      define WIN32_LEAN_AND_MEAN
#   endif
#   include <windows.h>
#   include <dbghelp.h>
#   pragma comment(lib, "dbghelp.lib")
#else
#   include <csignal>
#   include <execinfo.h>
#   include <dlfcn.h>
#   include <cxxabi.h>
#   include <unistd.h>
#   include <memory>
#   include <array>
#   include <cstdio>
#   include <cstdlib>
#endif

namespace mino::core::system {

    crash_callback crash_handler::s_callback = nullptr;

    namespace {
        std::atomic_flag g_handling_crash = ATOMIC_FLAG_INIT;
    } // namespace

#ifndef _WIN32
    namespace {
        const char* signal_to_name(int sig) {
            switch (sig) {
            case SIGSEGV: return "SIGSEGV (Segmentation Fault)";
            case SIGFPE:  return "SIGFPE (Floating-Point Exception)";
            case SIGILL:  return "SIGILL (Illegal Instruction)";
            case SIGABRT: return "SIGABRT (Abort)";
#ifdef SIGBUS
            case SIGBUS:  return "SIGBUS (Bus Error)";
#endif
            default:      return "Unknown Fatal Signal";
            }
        }
    } // namespace
#endif

#ifdef _WIN32
// track whether SymInitialize succeeded
    static bool g_symInitialized = false;
#endif

    void crash_handler::initialize(crash_callback callback) {
        s_callback = callback;

        std::set_terminate(crash_handler::cxx_terminate_handler);

#ifdef _WIN32
        SetUnhandledExceptionFilter(crash_handler::windows_exception_handler);
        // Initialize dbghelp symbols and set options
        if (SymInitialize(GetCurrentProcess(), NULL, TRUE)) {
            SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS);
            g_symInitialized = true;
        }
        else {
            g_symInitialized = false;
        }
#else
        // Use sigaction with SA_SIGINFO and SA_RESETHAND so a second fatal signal exits cleanly.
        const int signals[] = {
            SIGSEGV, SIGFPE, SIGILL, SIGABRT
    #ifdef SIGBUS
            , SIGBUS
    #endif
        };
        struct sigaction sa;
        std::memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = crash_handler::posix_signal_handler;
        sa.sa_flags = SA_SIGINFO | SA_RESETHAND;
        sigemptyset(&sa.sa_mask);

        for (int sig : signals) {
            sigaction(sig, &sa, nullptr);
        }
#endif
    }

#ifdef _WIN32
    long __stdcall crash_handler::windows_exception_handler(struct _EXCEPTION_POINTERS* info) {
        if (g_handling_crash.test_and_set(std::memory_order_acq_rel)) {
            return EXCEPTION_EXECUTE_HANDLER;
        }

        DWORD code = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0u;
        void* addr = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionAddress : nullptr;

        char reason_buf[160];
        _snprintf_s(
            reason_buf,
            sizeof(reason_buf),
            _TRUNCATE,
            "SEH Exception Code: 0x%08X at 0x%p",
            code,
            addr
        );

        handle_crash("Windows SEH Exception", reason_buf);
        return EXCEPTION_EXECUTE_HANDLER;
    }
#else
    void crash_handler::posix_signal_handler(int sig, siginfo_t* si, void* /*unused*/) {
        if (g_handling_crash.test_and_set(std::memory_order_acq_rel)) {
            _Exit(128 + (sig & 0xff));
        }

        char reason_buf[256];
        void* fault_addr = (si != nullptr) ? si->si_addr : nullptr;
        std::snprintf(
            reason_buf,
            sizeof(reason_buf),
            "%s (signal %d) at address %p",
            signal_to_name(sig),
            sig,
            fault_addr
        );

        handle_crash("POSIX Signal", reason_buf);
        _Exit(128 + (sig & 0xff));
    }

    std::string crash_handler::addr_to_line(void* addr) {
        char path[1024];
        ssize_t len = readlink("/proc/self/exe", path, sizeof(path) - 1);
        if (len <= 0) return "";
        path[len] = '\0';

        std::stringstream ss_addr;
        ss_addr << std::hex << reinterpret_cast<uintptr_t>(addr);

        // addr2line 명령어를 통해 함수명, 파일명, 라인 추출
        std::string cmd = "addr2line -e \"" + std::string(path) + "\" " + ss_addr.str() + " -f -C -i 2>/dev/null";

        std::array<char, 128> buffer;
        std::string result;

        auto pipe_deleter = [](FILE* f) {
            if (f) {
                pclose(f);
            }
            };
        std::unique_ptr<FILE, decltype(pipe_deleter)> pipe(popen(cmd.c_str(), "r"), pipe_deleter);

        if (!pipe) return "";

        while (fgets(buffer.data(), (int)buffer.size(), pipe.get()) != nullptr) {
            result += buffer.data();
        }

        if (!result.empty() && result.find("??") == std::string::npos) {
            std::replace(result.begin(), result.end(), '\n', ' ');
            while (!result.empty() && result.back() == ' ') {
                result.pop_back();
            }
            return " at " + result;
        }
        return "";
    }
#endif

    void crash_handler::cxx_terminate_handler() {
        if (g_handling_crash.test_and_set(std::memory_order_acq_rel)) {
            std::abort();
        }

        std::string reason = "Unhandled C++ Exception";
        if (auto ex = std::current_exception()) {
            try {
                std::rethrow_exception(ex);
            }
            catch (const std::exception& e) {
                reason += std::string(": ") + e.what();
            }
            catch (...) {
                reason += ": non-std::exception object";
            }
        }

        handle_crash("C++ Terminate", reason);
        std::abort();
    }

    std::vector<std::string> crash_handler::get_stack_trace() {
        std::vector<std::string> stack_frames;

#ifdef _WIN32
        void* stack[64];
        unsigned short frames = CaptureStackBackTrace(0, 64, stack, NULL);
        HANDLE process = GetCurrentProcess();

        for (unsigned short i = 0; i < frames; ++i) {
            const size_t bufSize = sizeof(SYMBOL_INFO) + MAX_SYM_NAME * sizeof(TCHAR);
            std::vector<char> buffer(bufSize);
            memset(buffer.data(), 0, bufSize);

            PSYMBOL_INFO symbol = reinterpret_cast<PSYMBOL_INFO>(buffer.data());
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen = MAX_SYM_NAME;

            DWORD64 displacement = 0;
            std::stringstream ss;

            if (g_symInitialized && SymFromAddr(process, (DWORD64)stack[i], &displacement, symbol)) {
                ss << "#" << i << " 0x" << std::hex << symbol->Address << " in " << symbol->Name;

                IMAGEHLP_LINE64 line;
                memset(&line, 0, sizeof(line));
                line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);
                DWORD lineDisplacement = 0;

                if (SymGetLineFromAddr64(process, (DWORD64)stack[i], &lineDisplacement, &line)) {
                    ss << " at " << line.FileName << ":" << std::dec << line.LineNumber;
                }
                stack_frames.push_back(ss.str());
            }
            else {
                stack_frames.push_back("#" + std::to_string(i) + " [Unknown Address]");
            }
        }
#else
        void* callstack[64];
        int frames = backtrace(callstack, 64);
        char** strs = backtrace_symbols(callstack, frames);

        for (int i = 0; i < frames; ++i) {
            std::string base = (strs && strs[i]) ? std::string(strs[i]) : "[Unknown Frame]";
            std::string line_info = addr_to_line(callstack[i]);
            if (!line_info.empty()) {
                stack_frames.push_back("#" + std::to_string(i) + " " + base + line_info);
            }
            else {
                stack_frames.push_back("#" + std::to_string(i) + " " + base);
            }
        }
        free(strs);
#endif
        return stack_frames;
    }

    void crash_handler::handle_crash(const std::string& type, const std::string& reason) {
        auto now = std::time(nullptr);
        std::tm tm_buf{};
#ifdef _WIN32
        localtime_s(&tm_buf, &now);
#else
        localtime_r(&now, &tm_buf);
#endif

        std::stringstream ss;
        ss << "=====================================================\n";
        ss << "[CRASH REPORT] " << std::put_time(&tm_buf, "%Y-%m-%d %H:%M:%S") << "\n";
        ss << "=====================================================\n";
        ss << "- Type: " << type << "\n";
        ss << "- Reason: " << reason << "\n";
        ss << "-----------------------------------------------------\n";
        ss << "[CALL STACK]\n";

        std::vector<std::string> trace = get_stack_trace();
        for (const auto& frame : trace) {
            ss << frame << "\n";
        }
        ss << "=====================================================\n";

        std::string full_log = ss.str();

        if (s_callback) {
            s_callback(full_log);
        }
        else {
            std::cerr << full_log << std::endl;
        }
    }

} // namespace mino::core::system


