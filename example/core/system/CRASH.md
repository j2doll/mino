## `core_crash` 예제

- `core_crash`
   - `crash`가 발생하는 예제
   - `coredump`와 관련 설정을 사용하지 않는 예제

- 예제 파일
   - [CMakeLists.txt](CMakeLists.txt) : core_crash 예제 빌드 설정
   - [crash.cpp](crash.cpp) : 크래시가 발생하는 예제 코드

- crash 가 발생한 경우 다음과 같은 결과가 발생
```
   1   │ [CRASH HANDLER CALLBACK] Crash occurred with log:
   2   │ =====================================================
   3   │ [CRASH REPORT] 2026-11-29 20:02:23
   4   │ =====================================================
   5   │ - Type: POSIX Signal
   6   │ - Reason: SIGSEGV (Segmentation Fault) (signal 11) at address (nil)
   7   │ -----------------------------------------------------
   8   │ [CALL STACK]
   9   │ #0 ./core_crash() [0x4048b8] at mino::core::system::crash_handler::get_stack_trace[abi:cxx11]() /home/jaytwo/workspace/github/mino/mino/core/src/mino/core/system/crash_handler.cpp: 241
  10   │ #1 ./core_crash() [0x404ed0] at mino::core::system::crash_handler::handle_crash(std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> > const&, std::__cxx11::basic_string<char, std::char_traits<char>, std::allocator<char> > const&) /home/jaytwo/workspace/github/mino/mino/core/src/mino/core/system/crash_handler.cpp:278
  11   │ #2 ./core_crash() [0x403fcf] at mino::core::system::crash_handler::posix_signal_handler(int, siginfo_t*, void*) /home/jaytwo/workspace/github/mino/mino/core/src/mino/core/system/crash_handler.cpp:137 (discriminator 6)
  12   │ #3 /lib64/libpthread.so.0(+0x12990) [0x75488d812990]
  13   │ #4 ./core_crash() [0x403987] at main /home/jaytwo/workspace/github/mino/example/core/system/crash.cpp:18 (discriminator 4)
  14   │ #5 /lib64/libc.so.6(__libc_start_main+0xe5) [0x75488c8235c5]
  15   │ #6 ./core_crash() [0x40384e]
  16   │ =====================================================

```

- `find_crash_location.py`를 사용하면 결과를 쉽게 분석 가능함
```
$ ./core_crash &> crash.txt

$ python3 find_crash_location.py -f crash.txt
=== Crash Location Analysis ===
- Most Likely Location: #4 main
- File/Line: /home/jaytwo/workspace/github/mino/example/core/system/crash.cpp:18
  [Source Context]
          16 |     // 의도적으로 크래시를 발생시키는 코드 (예: null 포인터 역참조)
          17 |     int* ptr = nullptr;
    >>>   18 |     *ptr = 42; // 이 줄에서 크래시 발생
          19 |
          20 |     // 이 코드는 실행되지 않음

```

- 크래시 로깅 파일을 생성하고 싶으면 다음 방법을 사용
```cpp
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

#include "mino/core/system/system.hpp"

#ifdef _WIN32
#   ifndef WIN32_LEAN_AND_MEAN
#       define WIN32_LEAN_AND_MEAN
#   endif
#   include <windows.h>
#else
#   include <limits.h>
#   include <unistd.h>
#endif

namespace {
    std::filesystem::path get_executable_dir() {
#ifdef _WIN32
        wchar_t buf[MAX_PATH];
        DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            return std::filesystem::path(buf).parent_path();
        }
#else
        char buf[PATH_MAX];
        ssize_t len = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
        if (len > 0) {
            buf[len] = '\0';
            return std::filesystem::path(buf).parent_path();
        }
#endif
        return std::filesystem::current_path();
    }

    std::string make_local_timestamp_yyyymmdd_hhmmss() {
        const auto now = std::chrono::system_clock::now();
        const std::time_t t = std::chrono::system_clock::to_time_t(now);
        std::tm tm_local{};
#ifdef _WIN32
        localtime_s(&tm_local, &t);
#else
        localtime_r(&t, &tm_local);
#endif
        std::ostringstream oss;
        oss << std::put_time(&tm_local, "%Y%m%d_%H%M%S");
        return oss.str();
    }
} // namespace

mino::core::system::crash_handler::initialize([](const std::string& crash_log) {
    std::cerr << "[CRASH HANDLER CALLBACK] Crash occurred with log:\n"
                << crash_log << std::endl;
    try {
        const std::filesystem::path dump_dir = get_executable_dir() / "dump";
        std::filesystem::create_directories(dump_dir);

        const std::string filename = make_local_timestamp_yyyymmdd_hhmmss() + ".txt";
        const std::filesystem::path dump_path = dump_dir / filename;

        std::ofstream ofs(dump_path, std::ios::out | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << crash_log;
            ofs.flush();
            std::cerr << "[CRASH DUMP SAVED] " << dump_path.string() << std::endl;
        } else {
            std::cerr << "[CRASH DUMP FAILED] Cannot open file: "
                        << dump_path.string() << std::endl;
        }
    } catch (const std::exception& e) {
        std::cerr << "[CRASH DUMP ERROR] " << e.what() << std::endl;
    }
});

```
