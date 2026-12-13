/* Dynamic music: small shared helpers (bounds-checked little-endian reader,
   Wwise short-id hash, logging). Port of DoomMusic's wwise-bank reader.rs and
   music-engine hash.rs. */
#ifndef DM_UTIL_H
#define DM_UTIL_H
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

namespace dm {

/* Logs one line to stderr with a "[dynmusic]" prefix. */
void log(const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 1, 2)))
#endif
    ;
/* True when -dynmusic-debug was given (or the debug option is on). */
extern bool g_debug;

struct ParseError : std::runtime_error {
    explicit ParseError(const std::string &m) : std::runtime_error(m) {}
};

/* Wwise short id: FNV-1 32 over the lowercase name. */
inline uint32_t wwiseHash(const char *name) {
    uint32_t h = 2166136261u;
    for (const char *p = name; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
        h *= 16777619u;
        h ^= c;
    }
    return h;
}

inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
inline uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4) << 32; }

/* Cursor over a byte range; every read throws ParseError past the end. */
class Reader {
public:
    Reader(const uint8_t *data, size_t size) : d_(data), n_(size), p_(0) {}
    size_t pos() const { return p_; }
    size_t size() const { return n_; }
    size_t remaining() const { return n_ - p_; }
    const uint8_t *here() const { return d_ + p_; }
    /* A capacity hint never larger than the unread bytes (misparsed counts must not allocate gigabytes). */
    size_t cap(size_t n) const { return n < remaining() ? n : remaining(); }
    void need(size_t k) const {
        if (k > remaining()) throw ParseError("read past end at offset " + std::to_string(p_));
    }
    const uint8_t *bytes(size_t k) { need(k); const uint8_t *b = d_ + p_; p_ += k; return b; }
    Reader sub(size_t k) { const uint8_t *b = bytes(k); return Reader(b, k); }
    void skip(size_t k) { bytes(k); }
    uint8_t u8() { return *bytes(1); }
    uint16_t u16() { return rd16(bytes(2)); }
    int16_t i16() { return (int16_t)u16(); }
    uint32_t u32() { return rd32(bytes(4)); }
    int32_t i32() { return (int32_t)u32(); }
    uint64_t u64() { return rd64(bytes(8)); }
    float f32() { uint32_t v = u32(); float f; memcpy(&f, &v, 4); return f; }
    double f64() { uint64_t v = u64(); double f; memcpy(&f, &v, 8); return f; }
    uint32_t peek32() const { need(4); return rd32(d_ + p_); }
    /* Wwise 7-bit variable length integer (big-endian groups, high bit = continue). */
    uint32_t var() {
        uint8_t cur = u8();
        uint32_t v = cur & 0x7F;
        int n = 0;
        while (cur & 0x80) {
            if (++n > 10) throw ParseError("bad variable int");
            cur = u8();
            v = (v << 7) | (cur & 0x7F);
        }
        return v;
    }
    std::string str(size_t k) {
        const uint8_t *b = bytes(k);
        size_t e = 0;
        while (e < k && b[e]) ++e;
        return std::string((const char *)b, e);
    }
    std::string stz() {
        size_t e = p_;
        while (e < n_ && d_[e]) ++e;
        if (e >= n_) throw ParseError("unterminated string");
        std::string s((const char *)d_ + p_, e - p_);
        p_ = e + 1;
        return s;
    }

private:
    const uint8_t *d_;
    size_t n_, p_;
};

/* Reads `len` bytes at `offset` of a file (UTF-8 path). Returns false on failure. */
bool readFileRange(const std::string &path, uint64_t offset, size_t len, std::vector<uint8_t> &out);
bool readWholeFile(const std::string &path, std::vector<uint8_t> &out);
bool fileExists(const std::string &path);
bool dirExists(const std::string &path);
uint64_t fileSize(const std::string &path);
/* File names (not paths) in a directory. */
std::vector<std::string> listDir(const std::string &dir);
std::string lower(std::string s);

} // namespace dm
#endif
