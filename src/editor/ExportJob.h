// Runs an export a little at a time on the main thread, so the window keeps drawing and can show a progress bar.
// The work is ordinary code in a function of its own; it pauses inside reportProgress() and goes on at the next step().
#pragma once
#include <functional>
#include <string>

namespace osteon {

struct ExportResult {
    int files = 0, failed = 0;  // files written; files that could not be written
    std::string folder;         // where they went
    std::string note;           // a warning, or why it failed
    bool ok() const { return files > 0 && failed == 0; }
};

class ExportJob {
public:
    ExportJob() = default;
    ~ExportJob();
    ExportJob(const ExportJob&) = delete;
    ExportJob& operator=(const ExportJob&) = delete;

    /** Takes the work; it begins at the first step(). False (nothing taken) while another job runs. */
    bool start(std::function<void(ExportJob&)> work);
    /** Goes on for about `milliseconds`. Returns whether there is more to do. */
    bool step(double milliseconds);
    bool running() const { return running_; }

    /** The part of the whole, 0..1, that the next reports cover. */
    void range(float from, float to);
    float progress() const { return progress_; }

    std::string now;            // what is being written, shown under the bar
    ExportResult result;

private:
    static void __stdcall entry(void* self);
    void report(size_t done, size_t total);
    std::function<void(ExportJob&)> work_;
    void* fiber_ = nullptr;
    void* main_ = nullptr;
    bool running_ = false;
    float from_ = 0, to_ = 1, progress_ = 0;
    double until_ = 0;
};

} // namespace osteon
