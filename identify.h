// Works out what a block of unexpected bytes is, and how worrying that is.
#ifndef PHANTIXEL_IDENTIFY_H
#define PHANTIXEL_IDENTIFY_H

#include "bytes.h"
#include <cmath>

struct Guess {
    int risk;           // 0 (harmless) to 100 (certainly hidden data)
    std::string what;
    Guess(int r, const std::string& w) : risk(r), what(w) {}
};

struct Signature {
    std::string bytes;
    int risk;
    const char* what;
};

// The first bytes of well-known file types, and the markers PixelCrypt Vault (the OOP project) puts before its data
inline const std::vector<Signature>& signatures() {
    static const char* const VAULT = "a password store made by PixelCrypt Vault";
    static const std::vector<Signature> list = {
        {"vLsb", 100, VAULT},
        {"STEGO:", 100, VAULT},
        {std::string("BMPS\0\0", 6), 100, VAULT},
        {std::string("GIFS\0\0", 6), 100, VAULT},
        {"Rar!\x1A\x07", 90, "a RAR archive"},
        {"7z\xBC\xAF\x27\x1C", 90, "a 7-Zip archive"},
        {"\x1F\x8B\x08", 80, "a GZIP archive"},
        {"\x7F" "ELF", 100, "a Linux program"},
        {"%PDF-", 80, "a PDF document"},
        {"#!/", 90, "a script"},
        {"\x89PNG\r\n\x1A\n", 70, "another picture (PNG)"},
        {"\xFF\xD8\xFF", 70, "another picture (JPG)"},
        {"GIF89a", 70, "another picture (GIF)"},
        {"GIF87a", 70, "another picture (GIF)"},
    };
    return list;
}

// Windows programs start with "MZ" and point to a second header that starts with "PE"
inline bool isWindowsProgram(const Bytes& d, size_t i) {
    return hasText(d, i, "MZ") && hasText(d, i + le32(d, i + 0x3C), std::string("PE\0\0", 4));
}

// A ZIP's marker is followed by a version and a packing method, which are both small numbers
inline bool isZip(const Bytes& d, size_t i) {
    return hasText(d, i, "PK\x03\x04") && le16(d, i + 4) < 100 && le16(d, i + 8) < 100;
}

// Risk 0 means nothing was recognised. Signatures shorter than `shortest` are left out.
inline Guess knownFileAt(const Bytes& d, size_t i, size_t shortest = 1) {
    unsigned first = at(d, i);
    if (first == 'M' && isWindowsProgram(d, i)) return Guess(100, "a Windows program");
    if (first == 'P' && isZip(d, i)) return Guess(90, "a ZIP archive (Office files and Android apps look the same)");
    for (const Signature& s : signatures())
        if ((Byte)s.bytes[0] == first && s.bytes.size() >= shortest && hasText(d, i, s.bytes)) return Guess(s.risk, s.what);
    return Guess(0, "");
}

// Looks through the whole block. Very short signatures turn up in large blocks by chance, so only longer ones count here.
inline Guess knownFileInside(const Bytes& d, size_t from, size_t to) {
    for (size_t i = from; i < to; i++) {
        Guess g = knownFileAt(d, i, 4);
        if (!g.risk) continue;
        if (i - from > 16) g.what += ", starting " + number(i - from) + " bytes in";
        return g;
    }
    return Guess(0, "");
}

// Looks for words that only make sense in a script
inline Guess scriptIn(const Bytes& d, size_t from, size_t to) {
    static const char* words[] = {"powershell", "<?php", "<script", "cmd.exe", "wscript.shell", "eval(",
                                  "frombase64string", "base64_decode", "/bin/sh", "/bin/bash"};
    std::string text(d.begin() + from, d.begin() + std::min(to, from + 1000000));
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    for (const char* w : words)
        if (text.find(w) != std::string::npos) return Guess(90, std::string("script code (contains \"") + w + "\")");
    return Guess(0, "");
}

// Base64 writes any file as plain letters and digits, which is how malware is often wrapped to get past filters
inline Guess base64In(const Bytes& d, size_t from, size_t to) {
    size_t run = 0;
    bool upper = false, lower = false, digit = false;
    for (size_t i = from; i < to; i++) {
        Byte c = d[i];
        if (c == '\r' || c == '\n') continue;
        bool u = c >= 'A' && c <= 'Z', l = c >= 'a' && c <= 'z', n = c >= '0' && c <= '9';
        if (!u && !l && !n && c != '+' && c != '/') {
            run = 0;
            upper = lower = digit = false;
            continue;
        }
        run++;
        upper |= u;
        lower |= l;
        digit |= n;
        if (run < 200 || !upper || !lower || !digit) continue;
        size_t start = i + 1 - std::min(i + 1 - from, (size_t)210);
        for (size_t k = start; k < i; k++)
            if (hasText(d, k, "TVqQ") || hasText(d, k, "TVpQ") || hasText(d, k, "TVoA"))
                return Guess(100, "a Windows program wrapped in Base64 text");
        return Guess(75, "a long block of Base64 text, which is often used to wrap files");
    }
    return Guess(0, "");
}

// How evenly the byte values are spread: close to 1 for encrypted or compressed data, about 0.7 for English
inline double randomness(const Bytes& d, size_t from, size_t to) {
    double count[256] = {0}, total = (double)(to - from), bits = 0;
    for (size_t i = from; i < to; i++) count[d[i]]++;
    for (double c : count)
        if (c > 0) bits -= c / total * std::log(c / total) / std::log(2.0);
    return bits / (std::log(std::min(total, 256.0)) / std::log(2.0));
}

// Needs from < to, with `to` inside the file
inline Guess identify(const Bytes& d, size_t from, size_t to) {
    size_t size = to - from;
    Guess g = knownFileAt(d, from);
    if (g.risk) return g;

    size_t blank = 0, readable = 0;
    for (size_t i = from; i < to; i++) {
        Byte c = d[i];
        if (c == 0 || c == 0xFF || c == ' ' || c == '\r' || c == '\n' || c == '\t') blank++;
        if ((c >= 32 && c < 127) || c == '\r' || c == '\n' || c == '\t') readable++;
    }
    if (blank == size) return Guess(5, "blank padding");
    if (size < 4) return Guess(10, "a few stray bytes");

    // The harmless explanations come after these three, so nothing dangerous can hide behind one
    g = knownFileInside(d, from, to);
    if (!g.risk) g = scriptIn(d, from, to);
    if (!g.risk) g = base64In(d, from, to);
    if (g.risk) return g;

    // If a program saves a smaller picture over a larger one without shortening the file, the end of the old one stays
    // behind. The "aCropalypse" bug (2023) did this in Google's and Microsoft's screenshot tools.
    if (size >= 12 && hasText(d, to - 8, "IEND\xAE\x42\x60\x82"))
        return Guess(45, "the end of an older, larger picture that this one was saved over. Cropped-out parts may be recoverable");
    if (size > 16 && hasText(d, to - 4, "SEFT"))
        return Guess(15, "what looks like the extra data Samsung cameras add");

    if (readable >= size * 0.95) return Guess(60, "readable text: \"" + printable(d, from, to, 40) + "\"");
    if (size >= 64 && randomness(d, from, to) > 0.93) return Guess(70, "scrambled data, as if it were encrypted or compressed");
    return Guess(50, "data of an unknown kind");
}

// Text and small blocks of data are normal inside a picture's information fields, so only clear warning signs count
// there: those with a risk of at least `least`
inline Guess identifyMetadata(const Bytes& d, size_t from, size_t to, int least = 75) {
    if (from >= to) return Guess(0, "");
    Guess g = identify(d, from, to);
    return g.risk >= least ? g : Guess(0, g.what);
}

#endif
