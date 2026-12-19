// How far a long job has come. Loops that write many frames or files report each one; nothing happens unless someone listens.
#pragma once
#include <cstddef>
#include <functional>

namespace osteon {

/** Set while a job with a progress bar runs (ExportJob), on the main thread only. */
inline std::function<void(size_t done, size_t total)> progressHook;

inline void reportProgress(size_t done, size_t total) { if (progressHook) progressHook(done, total); }

} // namespace osteon
