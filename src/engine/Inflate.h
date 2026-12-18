// Decompression for the layered image formats: DEFLATE (RFC 1951), zlib (RFC 1950), ZIP archives and LZF.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

/** Raw DEFLATE data. Fails (false) on damaged data or when the output would pass maxOut bytes. */
bool inflateRaw(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t maxOut);
/** zlib-wrapped DEFLATE (2-byte header, Adler-32 check at the end). */
bool inflateZlib(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t maxOut);
/** LZF (liblzf format, as Krita stores its tiles). `expected` is the exact output size. */
bool lzfDecompress(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t expected);

/** A ZIP archive read into memory: entry names and their contents on request. Stored and deflated entries only. */
class ZipReader {
public:
    bool open(std::vector<uint8_t> bytes, std::string& err);
    bool has(const std::string& name) const;
    /** The uncompressed contents of an entry; false (with err) when it is missing, damaged or too big. */
    bool read(const std::string& name, std::vector<uint8_t>& out, std::string& err) const;
    std::vector<std::string> names() const;

private:
    struct Entry { std::string name; uint32_t method = 0, compressed = 0, size = 0, offset = 0; };
    std::vector<uint8_t> bytes_;
    std::vector<Entry> entries_;
};

/** A PNG image as straight-alpha RGBA (8 or 16 bits, any colour type, interlaced or not). */
bool decodePng(const uint8_t* data, size_t size, int& w, int& h, std::vector<uint8_t>& rgba, std::string& err);

} // namespace osteon
