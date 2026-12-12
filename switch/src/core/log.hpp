#pragma once

#include <cstdarg>
#include <cstddef>
#include <string>

namespace moviearchive {

// Writes a line to the log file and to stdout (stdout is what `nxlink -s` shows).
void logf(const char* format, ...);

// Opens sdmc:/switch/MovieArchive/moviearchive.log for appending.
// Safe to call once, early in main().
void logInit(const std::string& path);

// Stops the logger before the app exits, so late writers do nothing.
void logShutdown();

const std::string& logPath();

// Names the operation this thread is busy with. If the thread dies, the crash
// handler prints the step, so the log says exactly where it stopped.
void logStep(const char* name);
const char* logCurrentStep();

}  // namespace moviearchive

#define MA_LOG(...) ::moviearchive::logf(__VA_ARGS__)
#define MA_STEP(name) ::moviearchive::logStep(name)
