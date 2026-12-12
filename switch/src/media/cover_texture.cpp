#include "media/cover_texture.hpp"

#include "core/safe_write.hpp"

#include <algorithm>
#include <atomic>
#include <climits>
#include <condition_variable>
#include <csetjmp>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iterator>
#include <map>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <vector>

#include <jpeglib.h>

#include <borealis.hpp>
#include <borealis/extern/nanovg/stb_image.h>

// Our copy of borealis (nanovg/nanovg_dk.h) has these two. They are declared
// here instead of including that header, because it also defines functions the
// borealis library already has, and two copies of them would not link. That
// header has C linkage, so these have it too.
extern "C" {
void nvgBeginUploadBatchDk(NVGcontext* ctx);
void nvgEndUploadBatchDk(NVGcontext* ctx);
}

#include "core/log.hpp"

namespace moviearchive::covertexture {
namespace {

// 1.66x the size of a cover on screen (162x243 points). Bigger pictures cost
// more to make and to send to the graphics chip with no gain on a 720p screen.
constexpr int kMaxWidth = 270;
// Keep many pictures: dropping one means it has to be decoded again when it
// comes back on screen, and a long scroll back and forth did that a lot.
constexpr int kMaxTextures = 400;

// One wait for the graphics chip costs a whole frame, no matter how many
// pictures travel in the batch. Covers arrive one at a time, so a batch waits
// for a few of them: three at hand, or kBatchWaitMs at most for the first one.
constexpr size_t kBatchCount = 3;
constexpr long kBatchWaitMs  = 120;

// A batch goes out at most once for each kUploadGapMs.
constexpr long kUploadGapMs = 12;

// Read ahead keeps at most this many covers waiting. Four rows is plenty: a
// fast scroll leaves the rest behind.
constexpr size_t kPrefetchMax = 28;

struct Entry
{
    int tex          = 0;  // 0 while the cover is not ready
    bool queued      = false;
    uint64_t lastUse = 0;
};

struct Result
{
    std::string path;
    std::vector<unsigned char> pixels;
    int width  = 0;
    int height = 0;
    bool ok    = false;
};

std::mutex gMutex;
std::condition_variable gWake;
std::map<std::string, Entry> gEntries;
std::deque<std::string> gQueue;     // files to decode for the grid
std::deque<std::string> gPrefetch;  // files to prepare ahead of the grid
std::vector<Result> gReady;      // decoded, waiting for the draw thread
// The thread object lives on the heap and is never joined: a std::thread that
// is destroyed while it still runs calls std::terminate, and detach() fails on
// this platform ("Function not implemented"), which crashed the app.
std::thread* gWorker      = nullptr;
bool gStarted             = false;
bool gSyncFallback        = false;  // no thread: decode on the draw thread
bool gStopping            = false;  // the app is closing
uint64_t gTicks           = 0;      // counts calls, not frames
int64_t gLastUploadUs     = 0;      // last time covers were sent to the chip
int64_t gFirstReadyUs     = 0;      // when the oldest waiting cover was ready

// The small copy of a cover sits next to it, in a small folder: one cover is
// then read and decoded in about 10 ms instead of 30 to 60.
std::string smallPathFor(const std::string& path)
{
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos)
        return std::string();
    return path.substr(0, slash) + "/small/" + path.substr(slash + 1);
}

bool fileExists(const std::string& path)
{
    struct stat info;
    return stat(path.c_str(), &info) == 0 && info.st_size > 0;
}

// Reads one cover from the card into memory. This is cheap (about 40 MB/s).
bool readFile(const std::string& path, std::vector<unsigned char>& out)
{
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr)
        return false;
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0) {
        fclose(file);
        return false;
    }
    out.resize(static_cast<size_t>(size));
    const size_t got = fread(out.data(), 1, out.size(), file);
    fclose(file);
    return got == out.size();
}

// libjpeg reports a broken file by jumping back here.
struct JpegError
{
    struct jpeg_error_mgr pub;
    jmp_buf jump;
};

void jpegErrorExit(j_common_ptr info)
{
    JpegError* error = reinterpret_cast<JpegError*>(info->err);
    longjmp(error->jump, 1);
}

// Decodes a JPEG at 1/N of its size. A full decode of a 1920x1080 cover took
// 100 to 400 ms on the Switch; at half size it is about four times faster, and
// the cover is never shown bigger than 324 pixels wide.
// Returns malloc'ed RGB pixels, or nullptr. Plain C types only, because longjmp
// skips destructors.
unsigned char* decodeJpegScaled(const unsigned char* data, size_t size,
    int& width, int& height, int& denom)
{
    jpeg_decompress_struct info;
    JpegError error;
    bool created = false;

    info.err = jpeg_std_error(&error.pub);
    error.pub.error_exit = jpegErrorExit;
    if (setjmp(error.jump) != 0) {
        if (created)
            jpeg_destroy_decompress(&info);
        return nullptr;
    }

    jpeg_create_decompress(&info);
    created = true;
    jpeg_mem_src(&info, data, static_cast<unsigned long>(size));
    jpeg_read_header(&info, TRUE);

    // Center crop to 2:3 will keep this much width. Shrink only as far as the
    // cover still needs: half of the crop must stay at least kMaxWidth wide.
    const int sourceWidth = static_cast<int>(info.image_width);
    const int sourceHeight = static_cast<int>(info.image_height);
    int cropWidth = std::min(sourceWidth, sourceHeight * 2 / 3);
    denom = 1;
    for (const int step : { 8, 4, 2 }) {
        if (cropWidth / step >= kMaxWidth) {
            denom = step;
            break;
        }
    }

    info.out_color_space = JCS_RGB;
    info.scale_num = 1;
    info.scale_denom = static_cast<unsigned int>(denom);
    jpeg_start_decompress(&info);

    width = static_cast<int>(info.output_width);
    height = static_cast<int>(info.output_height);
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) {
        jpeg_destroy_decompress(&info);
        return nullptr;
    }

    const size_t stride = static_cast<size_t>(width) * 3;
    unsigned char* pixels = static_cast<unsigned char*>(malloc(stride * static_cast<size_t>(height)));
    if (pixels == nullptr) {
        jpeg_destroy_decompress(&info);
        return nullptr;
    }

    while (info.output_scanline < info.output_height) {
        unsigned char* row = pixels + static_cast<size_t>(info.output_scanline) * stride;
        jpeg_read_scanlines(&info, &row, 1);
    }

    jpeg_finish_decompress(&info);
    jpeg_destroy_decompress(&info);
    return pixels;
}

// Writes the ready cover as a small JPEG, so it never has to be decoded from
// the big picture again. Plain C types only, because longjmp skips destructors.
bool writeSmall(const std::string& smallPath, const unsigned char* rgba, int width, int height)
{
    std::vector<unsigned char> rgb(static_cast<size_t>(width) * static_cast<size_t>(height) * 3);
    for (size_t i = 0, count = static_cast<size_t>(width) * static_cast<size_t>(height); i < count; i++) {
        rgb[i * 3 + 0] = rgba[i * 4 + 0];
        rgb[i * 3 + 1] = rgba[i * 4 + 1];
        rgb[i * 3 + 2] = rgba[i * 4 + 2];
    }

    jpeg_compress_struct info;
    JpegError error;
    unsigned char* out = nullptr;
    unsigned long outSize = 0;
    bool created = false;

    info.err = jpeg_std_error(&error.pub);
    error.pub.error_exit = jpegErrorExit;
    if (setjmp(error.jump) != 0) {
        if (created)
            jpeg_destroy_compress(&info);
        free(out);
        return false;
    }

    jpeg_create_compress(&info);
    created = true;
    jpeg_mem_dest(&info, &out, &outSize);
    info.image_width = static_cast<JDIMENSION>(width);
    info.image_height = static_cast<JDIMENSION>(height);
    info.input_components = 3;
    info.in_color_space = JCS_RGB;
    jpeg_set_defaults(&info);
    jpeg_set_quality(&info, 88, TRUE);
    jpeg_start_compress(&info, TRUE);
    while (info.next_scanline < info.image_height) {
        unsigned char* row = rgb.data() + static_cast<size_t>(info.next_scanline) * static_cast<size_t>(width) * 3;
        jpeg_write_scanlines(&info, &row, 1);
    }
    jpeg_finish_compress(&info);
    jpeg_destroy_compress(&info);

    // The same safe write the two JSON files use: the bytes go to <path>.tmp and
    // only then take the place of the small copy. A write that is cut short
    // leaves the old file, not half of a new one that the app would keep.
    const bool ok = safewrite::writeText(
        smallPath, std::string(reinterpret_cast<const char*>(out), outSize), nullptr);
    free(out);
    return ok;
}

// Cuts the middle 2:3 part of the picture out and makes it small, as RGBA.
// Each new pixel is the mean of the source block under it.
void scaleToCover(const unsigned char* source, int sourceWidth, int sourceHeight, int channels,
    Result& result)
{
    int cropWidth = std::min(sourceWidth, sourceHeight * 2 / 3);
    int cropHeight = cropWidth * 3 / 2;
    if (cropHeight > sourceHeight) {
        cropHeight = sourceHeight;
        cropWidth = sourceHeight * 2 / 3;
    }
    if (cropWidth < 8 || cropHeight < 8) {
        cropWidth = sourceWidth;
        cropHeight = sourceHeight;
    }
    const int left = (sourceWidth - cropWidth) / 2;
    const int top = (sourceHeight - cropHeight) / 2;

    const int targetWidth = std::max(1, std::min(cropWidth, kMaxWidth));
    const int targetHeight = std::max(1, targetWidth * cropHeight / cropWidth);

    result.width = targetWidth;
    result.height = targetHeight;
    result.pixels.resize(static_cast<size_t>(targetWidth) * static_cast<size_t>(targetHeight) * 4);

    const float stepX = static_cast<float>(cropWidth) / static_cast<float>(targetWidth);
    const float stepY = static_cast<float>(cropHeight) / static_cast<float>(targetHeight);
    for (int y = 0; y < targetHeight; y++) {
        const int yA = top + static_cast<int>(y * stepY);
        int yB = top + static_cast<int>((y + 1) * stepY);
        yB = std::min(std::max(yB, yA + 1), top + cropHeight);
        for (int x = 0; x < targetWidth; x++) {
            const int xA = left + static_cast<int>(x * stepX);
            int xB = left + static_cast<int>((x + 1) * stepX);
            xB = std::min(std::max(xB, xA + 1), left + cropWidth);

            uint32_t sum[3] = { 0, 0, 0 };
            uint32_t count = 0;
            for (int sy = yA; sy < yB; sy++) {
                const unsigned char* row = source
                    + (static_cast<size_t>(sy) * static_cast<size_t>(sourceWidth) + static_cast<size_t>(xA))
                        * static_cast<size_t>(channels);
                for (int sx = xA; sx < xB; sx++, row += channels) {
                    sum[0] += row[0];
                    sum[1] += row[1];
                    sum[2] += row[2];
                    count++;
                }
            }
            unsigned char* dst = &result.pixels[(static_cast<size_t>(y) * static_cast<size_t>(targetWidth)
                                                    + static_cast<size_t>(x))
                * 4];
            dst[0] = static_cast<unsigned char>(sum[0] / count);
            dst[1] = static_cast<unsigned char>(sum[1] / count);
            dst[2] = static_cast<unsigned char>(sum[2] / count);
            dst[3] = 255;
        }
    }
}

// Reads one cover, cuts it to 2:3 and makes it small. Runs on the worker.
Result decode(const std::string& path)
{
    Result result;
    result.path = path;

    const std::string small = smallPathFor(path);

    int width = 0, height = 0, denom = 1, channels = 3;
    unsigned char* pixels = nullptr;
    bool smallUsed = false;

    // The small copy first: about 20 KB, and it decodes at its own size.
    if (!small.empty() && fileExists(small)) {
        std::vector<unsigned char> bytes;
        if (readFile(small, bytes)) {
            pixels = decodeJpegScaled(bytes.data(), bytes.size(), width, height, denom);
            smallUsed = pixels != nullptr;
        }
    }

    if (pixels == nullptr) {
        std::vector<unsigned char> bytes;
        if (!readFile(path, bytes))
            return result;

        pixels = decodeJpegScaled(bytes.data(), bytes.size(), width, height, denom);

        if (pixels == nullptr) {
            // Not a JPEG that libjpeg can read (PNG, for example): let stb try.
            int stbWidth = 0, stbHeight = 0, stbChannels = 0;
            pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()),
                &stbWidth, &stbHeight, &stbChannels, 4);
            width = stbWidth;
            height = stbHeight;
            channels = 4;
            denom = 0;
        }
    }

    if (pixels == nullptr || width <= 0 || height <= 0)
        return result;

    scaleToCover(pixels, width, height, channels, result);

    if (channels == 4)
        stbi_image_free(pixels);
    else
        free(pixels);

    result.ok = true;

    // Keep the small copy, so this cover is cheap the next time it shows and
    // after the next start of the app.
    if (!smallUsed && !small.empty())
        writeSmall(small, result.pixels.data(), result.width, result.height);

    return result;
}

void workerLoop()
{
    while (true) {
        std::string path;
        {
            std::unique_lock<std::mutex> lock(gMutex);
            gWake.wait(lock, [] { return gStopping || !gQueue.empty() || !gPrefetch.empty(); });
            if (gStopping)
                return;
            if (!gQueue.empty()) {
                path = std::move(gQueue.front());
                gQueue.pop_front();
            } else {
                path = std::move(gPrefetch.front());
                gPrefetch.pop_front();
            }
        }

        // The grid may have asked for it, or loaded it, meanwhile.
        {
            std::lock_guard<std::mutex> lock(gMutex);
            const auto it = gEntries.find(path);
            if (it == gEntries.end() || it->second.tex > 0)
                continue;
        }

        Result result = decode(path);

        std::lock_guard<std::mutex> lock(gMutex);
        if (gReady.empty())
            gFirstReadyUs = brls::getCPUTimeUsec();
        gReady.push_back(std::move(result));
    }
}

void startWorker()
{
    if (gStarted)
        return;
    gStarted = true;
    // Both decoders keep their settings per thread, so this is safe here.
    stbi_set_unpremultiply_on_load(1);
    try {
        gWorker = new std::thread(workerLoop);
        MA_LOG("cover: decode thread started");
    } catch (const std::exception& error) {
        MA_LOG("cover: cannot start the decode thread: %s", error.what());
        gWorker = nullptr;
        gSyncFallback = true;
    }
}

void dropOldTextures()
{
    size_t held = 0;
    for (const auto& it : gEntries)
        if (it.second.tex > 0)
            held++;
    if (held <= kMaxTextures)
        return;

    NVGcontext* vg = brls::Application::getNVGContext();
    while (held > kMaxTextures) {
        auto oldest = gEntries.end();
        for (auto it = gEntries.begin(); it != gEntries.end(); ++it) {
            // About two frames pass for each 40 calls, so a picture used in
            // the last 40 calls can still be on screen. Leave it alone.
            if (it->second.tex <= 0 || it->second.lastUse + 40 >= gTicks)
                continue;
            if (oldest == gEntries.end() || it->second.lastUse < oldest->second.lastUse)
                oldest = it;
        }
        if (oldest == gEntries.end())
            return;  // every picture is on screen; stop here
        nvgDeleteImage(vg, oldest->second.tex);
        gEntries.erase(oldest);
        held--;
    }
    MA_LOG("cover: dropped old pictures, %zu held", held);
}

}  // namespace

int get(const std::string& path)
{
    if (path.empty())
        return 0;

    startWorker();

    bool decodeHere = false;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        Entry& entry = gEntries[path];
        entry.lastUse = gTicks;
        if (entry.tex > 0)
            return entry.tex;

        if (entry.queued)
            return 0;

        if (!gSyncFallback) {
            entry.queued = true;
            gQueue.push_back(path);
            gWake.notify_one();
            return 0;
        }
        decodeHere = true;
    }

    // No thread could be started, so the work goes here. Slower, but covers
    // still show up after the first look.
    if (decodeHere) {
        const Result result = decode(path);
        if (!result.ok)
            return 0;
        const int tex = nvgCreateImageRGBA(brls::Application::getNVGContext(),
            result.width, result.height, 0, result.pixels.data());
        if (tex <= 0)
            return 0;
        std::lock_guard<std::mutex> lock(gMutex);
        gEntries[path].tex = tex;
        return tex;
    }

    return 0;
}

void pump()
{
    gTicks++;

    const int64_t now = brls::getCPUTimeUsec();
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gReady.empty())
            return;

        // Not enough pictures yet: a wait costs the same for one picture and
        // for seven, so give the decoder a little time to add more.
        if (gReady.size() < kBatchCount && now - gFirstReadyUs < kBatchWaitMs * 1000)
            return;
    }

    // pump() is called by every cover, so a batch goes out at most once for
    // each kUploadGapMs.
    if (now - gLastUploadUs < kUploadGapMs * 1000)
        return;
    gLastUploadUs = now;

    std::vector<Result> ready;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        ready.swap(gReady);
    }

    NVGcontext* vg = brls::Application::getNVGContext();

    // One command list for all of them, and no wait: see DkRenderer.
    nvgBeginUploadBatchDk(vg);
    for (auto& result : ready) {
        std::lock_guard<std::mutex> lock(gMutex);
        const auto it = gEntries.find(result.path);
        if (it == gEntries.end())
            continue;  // the tile is gone
        it->second.queued = false;
        if (!result.ok)
            continue;

        const int tex = nvgCreateImageRGBA(vg, result.width, result.height, 0, result.pixels.data());
        if (tex > 0) {
            it->second.tex = tex;
            it->second.lastUse = gTicks;
        }
    }
    nvgEndUploadBatchDk(vg);

    dropOldTextures();
}

void prefetch(const std::string& path)
{
    if (path.empty())
        return;

    startWorker();

    std::lock_guard<std::mutex> lock(gMutex);
    if (gSyncFallback)
        return;

    Entry& entry = gEntries[path];
    if (entry.tex > 0 || entry.queued)
        return;

    entry.queued = true;
    gPrefetch.push_back(path);
    if (gPrefetch.size() > kPrefetchMax) {
        // The oldest one is behind the scroll now.
        const std::string dropped = gPrefetch.front();
        gPrefetch.pop_front();
        const auto it = gEntries.find(dropped);
        if (it != gEntries.end())
            it->second.queued = false;
    }
    gWake.notify_one();
}

void ensureSmall(const std::string& path)
{
    const std::string small = smallPathFor(path);
    if (small.empty() || fileExists(small))
        return;

    // decode() also writes the small copy when it is missing.
    const Result result = decode(path);
    if (!result.ok)
        MA_LOG("cover: cannot make a small copy of %s", path.c_str());
}

void shutdown()
{
    std::thread* worker = gWorker;
    if (worker == nullptr)
        return;

    {
        std::lock_guard<std::mutex> lock(gMutex);
        gStopping = true;
    }
    gWake.notify_all();

    if (worker->joinable())
        worker->join();
    delete worker;
    gWorker = nullptr;

    MA_LOG("cover: decode thread stopped");
}

}  // namespace moviearchive::covertexture
