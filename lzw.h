// LZW, the compression used inside GIF files. Runs of pixels that were seen before are replaced by a single number.
#ifndef PHANTIXEL_LZW_H
#define PHANTIXEL_LZW_H

#include "bytes.h"

// Unpacks exactly `count` pixels. Returns false if the data is damaged or too short.
inline bool unpackLzw(const Bytes& packed, int startBits, size_t count, Bytes& pixels) {
    if (startBits < 1 || startBits > 8) return false;
    const int clear = 1 << startBits, end = clear + 1;
    std::vector<int> before(4096);          // each run is an earlier run plus one more pixel
    Bytes pixel(4096), run;
    for (int i = 0; i < clear; i++) pixel[i] = (Byte)i;
    int known = end + 1, width = startBits + 1, last = -1;
    unsigned buffer = 0;
    int have = 0;
    size_t next = 0, target = pixels.size() + count;

    while (pixels.size() < target) {
        while (have < width) {
            if (next == packed.size()) return false;
            buffer |= (unsigned)packed[next++] << have;
            have += 8;
        }
        int code = buffer & ((1 << width) - 1);
        buffer >>= width;
        have -= width;
        if (code == clear) {
            known = end + 1;
            width = startBits + 1;
            last = -1;
            continue;
        }
        if (code == end || code > known || (code == known && last < 0) || (last < 0 && code > end)) return false;

        run.clear();
        int c = code == known ? last : code;        // the newest run may be used before it is complete
        for (; c > end; c = before[c]) run.push_back(pixel[c]);
        run.push_back(pixel[c]);
        for (size_t i = run.size(); i-- > 0 && pixels.size() < target;) pixels.push_back(run[i]);
        if (code == known && pixels.size() < target) pixels.push_back(run.back());

        if (last >= 0 && known < 4096) {
            before[known] = last;
            pixel[known++] = run.back();
            if (known == 1 << width && width < 12) width++;
        }
        last = code;
    }
    return true;
}

inline Bytes packLzw(const Bytes& pixels, int startBits) {
    const int clear = 1 << startBits, end = clear + 1;
    Bytes out;
    unsigned buffer = 0;
    int have = 0, known = end + 1, width = startBits + 1;
    std::vector<short> longer(4096 * 256, 0);       // longer[run * 256 + pixel] is that run with one more pixel
    std::vector<int> filled;
    auto put = [&](int code) {
        buffer |= (unsigned)code << have;
        for (have += width; have >= 8; have -= 8, buffer >>= 8) out.push_back((Byte)buffer);
    };

    put(clear);
    int run = -1;
    for (Byte p : pixels) {
        if (run < 0) {
            run = p;
            continue;
        }
        int slot = run * 256 + p;
        if (longer[slot]) {
            run = longer[slot];
            continue;
        }
        put(run);
        run = p;
        if (known < 4096) {
            if (known == 1 << width) width++;
            longer[slot] = (short)known++;
            filled.push_back(slot);
        } else {                                    // the list is full, so start again
            put(clear);
            for (int f : filled) longer[f] = 0;
            filled.clear();
            known = end + 1;
            width = startBits + 1;
        }
    }
    put(run);
    if (known == 1 << width && width < 12) width++;
    put(end);
    if (have) out.push_back((Byte)buffer);
    return out;
}

#endif
