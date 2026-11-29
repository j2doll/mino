#include <iostream>
#include <cassert>
#include <vector>
#include <string>
#include <chrono>
#include <thread>

#include "mino/core/system/system.hpp"

int main(int argc, char* argv[]) {
    // crash_handler 초기화
    mino::core::system::crash_handler::initialize([](const std::string& crash_log) {
        std::cerr << "[CRASH HANDLER CALLBACK] Crash occurred with log:\n" << crash_log << std::endl;
    });

    // 의도적으로 크래시를 발생시키는 코드 (예: null 포인터 역참조)
    int* ptr = nullptr;
    *ptr = 42; // 이 줄에서 크래시 발생

    // 이 코드는 실행되지 않음
    std::cout << "This line will not be executed due to the crash." << std::endl;

    return 0;
}

