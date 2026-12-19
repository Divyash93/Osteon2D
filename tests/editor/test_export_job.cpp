// ExportJob: the work pauses when its time is up, goes on at the next step, and its result says what happened.
#include "ExportJob.h"
#include "Progress.h"
#include "../Test.h"
#include <stdexcept>
#include <vector>

using namespace osteon;

TEST(export_job_runs_in_steps) {
    ExportJob job;
    int at = 0;
    CHECK(job.start([&](ExportJob& j) {
        std::vector<int> local(100, 7); // lives on the job's own stack across the pauses
        j.range(0, 0.5f);
        for (int i = 1; i <= 4; i++) { at = i; reportProgress(i, 4); }
        j.range(0.5f, 1);
        reportProgress(1, 2);
        j.result.files = local[99];
    }));
    CHECK(!job.start([](ExportJob&) {})); // one at a time
    CHECK(at == 0);
    CHECK(job.step(0));
    CHECK(at == 1);
    CHECK_NEAR(job.progress(), 0.125, 1e-5);
    reportProgress(4, 4); // outside the job nobody listens
    CHECK_NEAR(job.progress(), 0.125, 1e-5);
    float last = job.progress();
    while (job.step(0)) { CHECK(job.progress() >= last); last = job.progress(); }
    CHECK(!job.running() && job.progress() == 1 && job.result.files == 7 && job.result.ok());
    // The same job can be used again, and with enough time it is done in one step.
    CHECK(job.start([](ExportJob& j) { for (int i = 0; i < 10; i++) reportProgress(i, 10); j.result.failed = 1; }));
    CHECK(job.progress() == 0 && job.result.files == 0);
    CHECK(!job.step(1e9));
    CHECK(!job.result.ok());
}

TEST(export_job_keeps_errors_inside) {
    ExportJob job;
    job.start([](ExportJob&) { reportProgress(1, 2); throw std::runtime_error("disk full"); });
    while (job.step(0)) {}
    CHECK(job.result.failed == 1 && job.result.note == "disk full" && !job.result.ok());
}
