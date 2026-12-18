// DEFLATE compression (RFC 1951): LZ77 with the fixed Huffman codes, or stored blocks where those come out smaller.
// Small and dependency-free; browsers read the output with DecompressionStream("deflate-raw").
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace osteon {

/** Raw DEFLATE data (no zlib header). level 1..9 trades speed for size (how far matches are searched). */
std::vector<uint8_t> deflateRaw(const uint8_t* data, size_t size, int level = 6);

} // namespace osteon
