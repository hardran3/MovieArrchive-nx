#include <borealis.hpp>
#include <switch.h>

#include <cstdlib>
#include <cstring>
#include <exception>
#include <functional>
#include <memory>

#include "activity/library_activity.hpp"
#include "core/build_info.hpp"
#include "core/log.hpp"
#include "media/cover_cache.hpp"
#include "media/cover_texture.hpp"

namespace {

void installCrashHandler()
{
    std::set_terminate([]() {
        const char* step = moviearchive::logCurrentStep();
        if (auto current = std::current_exception()) {
            try {
                std::rethrow_exception(current);
            } catch (const std::exception& error) {
                MA_LOG("CRASH terminate: %s (step: %s)", error.what(), step ? step : "?");
            } catch (...) {
                MA_LOG("CRASH terminate: unknown exception (step: %s)", step ? step : "?");
            }
        } else {
            MA_LOG("CRASH terminate: no active exception (step: %s)", step ? step : "?");
        }
        std::fflush(nullptr);
        std::abort();
    });
}

// Uses the borealis delay queue instead of another thread.
void startHeartbeat()
{
    auto tick = std::make_shared<std::function<void()>>();
    *tick = [tick]() {
        MA_LOG("heartbeat: covers pending %zu", moviearchive::CoverCache::instance().pending());
        brls::delay(5000, *tick);
    };
    brls::delay(5000, *tick);
}

}  // namespace

int main(int argc, char* argv[])
{
    // Sends stdout to the PC when an nxlink server is running. Does nothing
    // useful when there is none, so it is safe to keep on.
    const int nxlinkSocket = nxlinkStdio();

    MA_STEP("log init");
    moviearchive::logInit("sdmc:/switch/MovieArchive/moviearchive.log");
    // The same stamp the Settings screen shows, so the log and the screen name
    // one build.
    MA_LOG("start: MovieArchive %s build %s %s (args %d, nxlink socket %d)",
        moviearchive::buildinfo::appVersion(), moviearchive::buildinfo::date(),
        moviearchive::buildinfo::time(), argc, nxlinkSocket);
    installCrashHandler();

    const AppletType appletType = appletGetAppletType();
    MA_LOG("mode: applet type %d (3 = application, i.e. title override; 1 = applet)", static_cast<int>(appletType));

    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "-d") == 0) {
            brls::Logger::setLogLevel(brls::LogLevel::LOG_DEBUG);
            MA_LOG("log level: debug");
        } else if (std::strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            brls::Logger::setLogOutput(std::fopen(argv[++i], "w+"));
        } else if (std::strcmp(argv[i], "-v") == 0) {
            brls::Application::enableDebuggingView(true);
            MA_LOG("debugging view: on");
        }
    }

    MA_STEP("borealis init");
    if (!brls::Application::init()) {
        brls::Logger::error("Unable to init Borealis application");
        MA_LOG("CRASH: borealis init failed");
        moviearchive::logShutdown();
        return EXIT_FAILURE;
    }
    MA_LOG("borealis ready");

    MA_STEP("window");
    brls::Application::createWindow("Movie Archive");
    brls::Application::getPlatform()->setThemeVariant(brls::ThemeVariant::DARK);
    // Lets the + button close the app (borealis has this off by default).
    brls::Application::setGlobalQuit(true);

    MA_STEP("push activity");
    brls::Application::pushActivity(new moviearchive::LibraryActivity());
    MA_LOG("library activity pushed");

    startHeartbeat();

    MA_STEP("main loop");
    MA_LOG("main loop start");
    while (true) {
        bool running = false;
        try {
            running = brls::Application::mainLoop();
        } catch (const std::exception& error) {
            MA_LOG("CRASH in main loop: %s (step: %s)", error.what(), moviearchive::logCurrentStep());
            break;
        }
        if (!running)
            break;
    }

    MA_STEP("shutdown");
    MA_LOG("main loop ended");
    moviearchive::CoverCache::instance().stop();
    moviearchive::covertexture::shutdown();
    moviearchive::logShutdown();

    return EXIT_SUCCESS;
}
