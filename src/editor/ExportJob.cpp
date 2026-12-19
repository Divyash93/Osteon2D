#include "ExportJob.h"
#include "Progress.h"
#include <windows.h>
#include <algorithm>
#include <exception>
#include <new>
#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/asan_interface.h>
#endif

namespace osteon {

static double nowMs() {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return t.QuadPart * 1000.0 / f.QuadPart;
}

// AddressSanitizer does not know fibers: after an exception its marks stay on the fiber's stack, and the next thread that
// Windows gives the same memory would be reported. The marks are cleared before the stack is freed.
static void clearStackMarks() {
#ifdef __SANITIZE_ADDRESS__
    ULONG_PTR low = 0, high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    __asan_unpoison_memory_region((void*)low, high - low);
#endif
}

ExportJob::~ExportJob() { if (fiber_) DeleteFiber(fiber_); }

bool ExportJob::start(std::function<void(ExportJob&)> work) {
    if (running_ || !work) return false;
    work_ = std::move(work);
    from_ = progress_ = 0;
    to_ = 1;
    now.clear();
    result = {};
    running_ = true;
    return true;
}

void ExportJob::range(float from, float to) {
    from_ = std::clamp(from, 0.0f, 1.0f);
    to_ = std::clamp(to, from_, 1.0f);
    progress_ = std::max(progress_, from_);
}

void ExportJob::report(size_t done, size_t total) {
    if (total) progress_ = std::max(progress_, from_ + (to_ - from_) * std::min(1.0f, (float)done / total)); // never backwards
    if (nowMs() >= until_) SwitchToFiber(main_);
}

void __stdcall ExportJob::entry(void* self) {
    ExportJob& job = *(ExportJob*)self;
    // Nothing may leave a fiber: whatever goes wrong becomes the job's result.
    try {
        job.work_(job);
    } catch (const std::bad_alloc&) {
        job.result.failed++;
        job.result.note = "Not enough memory; lower the size or the frame range";
    } catch (const std::exception& e) {
        job.result.failed++;
        job.result.note = e.what();
    }
    job.progress_ = 1;
    job.running_ = false;
    clearStackMarks();
    SwitchToFiber(job.main_); // step() deletes this fiber
}

bool ExportJob::step(double milliseconds) {
    if (!running_) return false;
    if (!main_) main_ = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiberEx(nullptr, FIBER_FLAG_FLOAT_SWITCH);
    if (!fiber_ && main_) fiber_ = CreateFiberEx(0, 8 << 20, FIBER_FLAG_FLOAT_SWITCH, entry, this);
    if (!fiber_) { // never seen; then the work simply runs in one go
        work_(*this);
        progress_ = 1;
        running_ = false;
    } else {
        until_ = nowMs() + milliseconds;
        progressHook = [this](size_t done, size_t total) { report(done, total); };
        SwitchToFiber(fiber_);
        progressHook = nullptr;
    }
    if (!running_) {
        if (fiber_) DeleteFiber(fiber_);
        fiber_ = nullptr;
        work_ = nullptr;
    }
    return running_;
}

} // namespace osteon
