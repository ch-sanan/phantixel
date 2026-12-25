// Small helpers for reading numbers and text out of a file's raw bytes.
// Every read is checked, so a damaged or hostile file can't make Phantixel read past the end.
#ifndef PHANTIXEL_BYTES_H
#define PHANTIXEL_BYTES_H

#include <algorithm>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

typedef unsigned char Byte;
typedef std::vector<Byte> Bytes;

// The byte at position i, or 0 if that is past the end
inline unsigned at(const Bytes& d, size_t i) { return i < d.size() ? d[i] : 0; }

// Numbers stored in several bytes: "be" has the biggest part first, "le" the smallest
inline unsigned be16(const Bytes& d, size_t i) { return at(d, i) << 8 | at(d, i + 1); }
inline unsigned be32(const Bytes& d, size_t i) { return be16(d, i) << 16 | be16(d, i + 2); }
inline unsigned le16(const Bytes& d, size_t i) { return at(d, i) | at(d, i + 1) << 8; }
inline unsigned le32(const Bytes& d, size_t i) { return le16(d, i) | le16(d, i + 2) << 16; }

// True if the bytes at position i are exactly this text
inline bool hasText(const Bytes& d, size_t i, const std::string& text) {
    if (i > d.size() || text.size() > d.size() - i) return false;
    return std::equal(text.begin(), text.end(), d.begin() + i,
                      [](char a, Byte b) { return (Byte)a == b; });
}

inline std::string number(size_t n) { return std::to_string(n); }

inline std::string sizeText(size_t n) {
    std::ostringstream s;
    s.precision(1);
    s << std::fixed;
    if (n < 10000) s << n << (n == 1 ? " byte" : " bytes");
    else if (n < 1000000) s << n / 1000.0 << " KB";
    else s << n / 1000000.0 << " MB";
    return s.str();
}

// Text from inside a file can contain control codes that change how a terminal behaves, so only plain characters are shown
inline std::string printable(const Bytes& d, size_t from, size_t to, size_t most) {
    std::string s;
    for (size_t i = from; i < to && i < d.size(); i++) {
        if (s.size() == most) return s + "...";
        s += d[i] >= 32 && d[i] < 127 ? (char)d[i] : '.';
    }
    return s;
}

// Overwrites a secret, so it doesn't stay behind in memory that is no longer used
template <class Container> void wipe(Container& secret) {
    // `volatile` stops the compiler from leaving this out because nobody reads the result
    volatile char* p = secret.empty() ? nullptr : (volatile char*)&secret[0];
    for (size_t i = 0; i < secret.size() * sizeof secret[0]; i++) p[i] = 0;
    secret.clear();
}

#endif
