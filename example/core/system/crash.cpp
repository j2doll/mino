#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

#include "mino/core/system/system.hpp"
#include "mino/core/zip/zip.hpp"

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


int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    namespace mcz = mino::core::zip;
    namespace fs = std::filesystem;

    // crash_handler 초기화
    /*
    mino::core::system::crash_handler::initialize([](const std::string& crash_log) {
        std::cerr << "[CRASH HANDLER CALLBACK] Crash occurred with log:\n" << crash_log << std::endl;
    });
    //*/

    // crash_handler 초기화 시, 크래시 로그를 파일로 저장하는 예제
    mino::core::system::crash_handler::initialize([](const std::string& crash_log) {
        std::cerr << "[CRASH HANDLER CALLBACK] Crash occurred with log:\n"
                    << crash_log << std::endl;
        try {
            const std::filesystem::path dump_dir = get_executable_dir() / "dump";
            std::filesystem::create_directories(dump_dir);

            const std::string dump_filename = make_local_timestamp_yyyymmdd_hhmmss() + ".txt";
            const std::string zip_filename = make_local_timestamp_yyyymmdd_hhmmss() + ".zip";
            const std::filesystem::path dump_path = dump_dir / dump_filename;
            const std::filesystem::path zip_path = dump_dir / zip_filename;

            std::ofstream ofs(dump_path, std::ios::out | std::ios::trunc);
            if (ofs.is_open()) {
                ofs << crash_log;
                ofs.flush();
                ofs.close();

                // ZIP 압축
                bool zip_success = true;
                std::vector<uint8_t> empty_buffer;
                mcz::zip_archiver archiver;
                bool overwrite = true;
                auto compression_level = mcz::compression_level::default_level;
                auto compression_encoding = mcz::path_encoding::utf8;
                zip_success &= archiver.init(zip_path, overwrite, compression_level, compression_encoding);
                zip_success &= archiver.add_file_from_disk(dump_path, dump_filename);
                zip_success &= archiver.finish();

                fs::remove(dump_path); // 원본 로그 파일 삭제

                std::cerr << "[CRASH DUMP SAVED] " << zip_path.string() << std::endl;
            } else {
                std::cerr << "[CRASH DUMP FAILED] Cannot open file: " << dump_path.string() << std::endl;
            }
        } catch (const std::exception& e) {
            std::cerr << "[CRASH DUMP ERROR] " << e.what() << std::endl;
        }
    });
    //*/

    // 의도적으로 크래시를 발생시키는 코드 (예: null 포인터 역참조)
    int* ptr = nullptr;
    *ptr = 42; // 이 줄에서 크래시 발생

    // 이 코드는 실행되지 않음
    std::cout << "This line will not be executed due to the crash." << std::endl;

    return 0;
}

