#include <iostream>
#include <string>
#include <memory>
#include <thread>
#include <chrono>

#include "mino/core/log/tinylog/tinylog.hpp"
#include "mino/core/subsystem/subsystem_master_channel.hpp"

int main(int argc, char* argv[]) {
    namespace mcss = mino::core::subsystem;
    namespace mcl = mino::core::log::tinylog;

    using console_sink_config = mcl::console_sink_config;

    console_sink_config cscfg;
#if defined(_WIN32)
    cscfg.encoding = mcl::encoding_type::cp949;
    cscfg.eol = mcl::eol_type::crlf;
#else
    cscfg.encoding = mcl::encoding_type::utf8;
    cscfg.eol = mcl::eol_type::lf;
#endif
    auto console = std::make_shared<mcl::console_sink>("master_console", cscfg);
    auto logger = std::make_shared<mcl::logger>("master");
    logger->add_sink(console);

    mcl::logger::register_logger(logger);

    std::string worker_bin = std::string(CMAKE_WORKER_EXE); // "example_worker"

    if (argc > 1) { // 명령행 인자로 워커 바이너리 경로를 지정할 수 있음
        worker_bin = argv[1];
    }

    logger->info("<cyan>=======================================================</cyan>");
    logger->info("<cyan>[서브시스템 마스터 세션 시작]</cyan>");
    logger->info(" - 마스터 바이너리 : {}", std::string{ argv[0] });
    logger->info(" - 워커 바이너리 : {}", worker_bin);
    logger->info("<cyan>=======================================================</cyan>");

    mcss::master_channel channel;
    channel.set_logger(logger);

    // 워커(example_worker) => 마스터(example_master) 콜백 등록
    channel.on_event([](const std::string& event_name, const std::string& payload) {
        namespace mcl = mino::core::log::tinylog;
        auto ml = mcl::logger::get("master");
        auto log_info = [&ml](auto&&... args) { if (ml) ml->info(std::forward<decltype(args)>(args)...); };
        auto log_error = [&ml](auto&&... args) { if (ml) ml->error(std::forward<decltype(args)>(args)...); };

        log_info("<magenta>[워커 자율 푸시 수신]</magenta> 이벤트: '<green>{}</green>' -> 본문: '<yellow>{}</yellow>'", event_name, payload);
    });

    if (!channel.spawn(worker_bin)) { // 워커 프로세스 기동
        logger->error("<red>워커 프로세스 기동 실패</red>: {}", worker_bin);
        return 1;
    }

    // 편의를 위해 RPC 호출을 위한 execute_rpc 람다 정의.
    auto execute_rpc = [&channel](const std::string& cmd, const std::string& payload) {
        namespace mcl = mino::core::log::tinylog;
        auto ml = mcl::logger::get("master");
        auto log_info = [&ml](auto&&... args) { if (ml) ml->info(std::forward<decltype(args)>(args)...); };
        auto log_error = [&ml](auto&&... args) { if (ml) ml->error(std::forward<decltype(args)>(args)...); };

        log_info("[Master -> Worker] 송신: CMD='<green>{}</green>', DATA='<yellow>{}</yellow>'", cmd, payload);

        std::string status, response;
        if (channel.call(cmd, payload, status, response)) {
            // [1] 응답 수신 성공
            if (status == "OK") {
                // [1-1] 응답도 수신되었고, STATUS도 OK
                log_info("[Worker -> Master] <green>성공</green>: STATUS='<green>{}</green>', DATA='<yellow>{}</yellow>'", status, response);
            }
            else {
                // [1-2] 응답은 수신되었으나, STATUS가 OK가 아님
                log_error("[Worker -> Master] <red>오류</red>: STATUS='<red>{}</red>', 사유='<yellow>{}</yellow>'", status, response);
            }
        }
        else {
            // [2] 응답이 아예 수신되지 않음
            // 예상 원인:
            //   - 워커 프로세스가 죽음. (워커 프로세스는 crash 되었거나, 정상 종료되었을 수도 있음)
            //   - 채널이 끊김. (워커 프로세스가 죽어서 채널이 끊어졌거나, 워커 프로세스가 정상 종료되어 채널이 닫혔을 수도 있음)
            //   - 통신을 못하게 하는 백신 등의 방해. (워커 프로세스가 살아있어도, 방화벽이나 백신이 통신을 막으면 응답이 안 올 수 있음)
            log_error("<red>워커 프로세스로부터 응답을 읽지 못했습니다.</red>");
        }
    };

    // 명령 "INIT"을 송신함
    execute_rpc("INIT", "마스터 컨트롤러 클라이언트 (v1.0)");
    // 호출된 람다는 하단과 동일한 처리임.
    // if (channel.call("INIT", "마스터 컨트롤러 클라이언트 (v1.0)", status, response)) {
    //   /*응답*/ if (status == "OK") { /*성공*/ } else { /*실패*/ }
    // } else { /*무응답*/ }

    // 워커의 백그라운드 이벤트가 도착할 시간을 주기 위해 대기하며 상호작용
    logger->info("--- 워커의 자율 백그라운드 이벤트 수신 대기 중 (1.5초) ---");
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));

    // 명령 "CALC"을 송신함
    execute_rpc("CALC", "150 + 350");

    logger->info("--- 워커의 추가 이벤트 수신 대기 중 (1.5초) ---");
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));

    // 명령 "QUI"을 송신함
    execute_rpc("QUIT", "");

    channel.close(); // 워커 프로세스 종료 후 채널 닫기
    logger->info("<cyan>=======================================================</cyan>");
    logger->info("<cyan>[서브시스템 마스터 세션 정상 완료]</cyan>");
    logger->info("<cyan>=======================================================</cyan>");

    return 0;
}
