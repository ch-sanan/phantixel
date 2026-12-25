// Finds messages hidden in the lowest bit of each pixel value.
// Changing that bit moves a colour by 1 step out of 255, which nobody can see.
#ifndef PHANTIXEL_LOWBITS_H
#define PHANTIXEL_LOWBITS_H

#include "identify.h"
#include "report.h"
#include <cstdlib>

struct Picture {
    int width, height;
    int channels;       // 1 grey, 2 grey + transparency, 3 red-green-blue, 4 red-green-blue + transparency
    Bytes data;         // rows from top to bottom, with no gaps
    Picture() : width(0), height(0), channels(0) {}
};

// Makes the lowest bit a copy of the highest one. It then says nothing new, so nothing can be hidden in it.
// The value moves by 1 step out of 255 at most, and pure black (0) and pure white (255) stay as they are.
inline Byte withoutLowBit(int v) { return (Byte)((v & 0xFE) | v >> 7); }

// True if these values were cleaned that way
inline bool lowBitsAreEmpty(const Bytes& d, size_t from, size_t to) {
    for (size_t i = from; i < to; i++)
        if (d[i] != withoutLowBit(d[i])) return false;
    return true;
}

// ---------- Test 1: readable messages ----------

// Hiding tools read pixels in different orders, so the bits are tried in each of the common ones
struct BitOrder {
    std::vector<int> channels;
    bool byColumn;
    bool lowestFirst;
};

inline Bytes readLowBits(const Picture& p, const BitOrder& order, size_t count) {
    Bytes out;
    int value = 0, have = 0;
    size_t pixels = (size_t)p.width * p.height;
    for (size_t k = 0; k < pixels && out.size() < count; k++) {
        size_t x = order.byColumn ? k / p.height : k % p.width;
        size_t y = order.byColumn ? k % p.height : k / p.width;
        for (int c : order.channels) {
            int bit = p.data[(y * p.width + x) * p.channels + c] & 1;
            value |= bit << (order.lowestFirst ? have : 7 - have);
            if (++have == 8) {
                out.push_back((Byte)value);
                value = have = 0;
            }
        }
    }
    return out;
}

inline bool isReadable(Byte c) { return (c >= 32 && c < 127) || c == '\n' || c == '\r' || c == '\t'; }

// How many readable characters there are from position i, or 0 if they don't look like real writing
inline size_t messageLength(const Bytes& b, size_t i) {
    size_t count[256] = {0}, n = 0, most = 0, upper = 0, lower = 0, digits = 0;
    for (; i + n < b.size() && isReadable(b[i + n]); n++) {
        Byte c = b[i + n];
        most = std::max(most, ++count[c]);
        upper += c >= 'A' && c <= 'Z';
        lower += c >= 'a' && c <= 'z';
        digits += c >= '0' && c <= '9';
    }
    // Flat and see-through areas give repeating patterns such as "wwwwUwww". Real writing uses a mix of characters.
    if (n < 12 || most > n * 0.35 || upper + lower + digits + count[' '] < n * 0.7) return 0;

    // Some pictures give readable characters all the way through by luck. A hidden message stands out from what follows it.
    size_t after = 1, readable = 1;
    for (size_t k = i + n + 1; k < b.size(); k++, after++) readable += isReadable(b[k]);
    double usual = std::max(0.37, (double)readable / (after + 1));      // 0.37 is the share for purely random bits
    // Words mostly use one kind of letter. A jumble such as "@AWBT4uC!6rG" is likelier to be luck, so it has to be longer.
    bool words = std::max(std::max(upper, lower), digits) + count[' '] >= n * 0.6;
    return std::pow(usual, (double)n) < (words ? 3e-6 : 1e-9) ? n : 0;
}

inline void findMessage(const Picture& p, Report& r) {
    std::vector<std::vector<int>> sets;
    if (p.channels >= 3) sets = {{0, 1, 2}, {2, 1, 0}, {0}, {1}, {2}};
    else sets = {{0}};
    if (p.channels == 4) sets.push_back({0, 1, 2, 3});
    if (p.channels == 4) sets.push_back({3});
    if (p.channels == 2) sets.push_back({1});

    size_t room = (size_t)p.width * p.height * p.channels;  // in bits
    for (const std::vector<int>& channels : sets) {
        for (int way = 0; way < 4; way++) {
            BitOrder order = {channels, (way & 1) != 0, (way & 2) != 0};
            Bytes b = readLowBits(p, order, 1024);
            // Many tools write the message length first, as a 4-byte number
            bool hasLength = (be32(b, 0) > 0 && be32(b, 0) <= room) || (le32(b, 0) > 0 && le32(b, 0) <= room);
            for (size_t start = 0; start <= (hasLength ? 4u : 0u); start += 4) {
                Guess g = knownFileAt(b, start);
                size_t n = messageLength(b, start);
                if (g.risk) {
                    r.add(95, "The lowest pixel bits hold " + g.what);
                    return;
                }
                if (n) {
                    r.add(95, "The lowest pixel bits spell out a message: \"" + printable(b, start, start + n, 40) + "\"");
                    return;
                }
            }
        }
    }
}

// Stego Password Vault (the PF project) scrambles text with XOR, writes 1 bit into each byte of the file, and ends
// with a zero character. XOR-ing ordinary text with an ordinary key always leaves the top bit of every character at 0.
// In an untouched picture that bit is random, so a long run of zeros there gives the vault away without knowing the key.
inline size_t scrambledTextLength(const Bytes& file, size_t start) {
    std::vector<int> codes;
    for (size_t i = start; i + 8 <= file.size() && codes.size() < 2000; i += 8) {
        int c = 0;
        for (int k = 0; k < 8; k++) c = c << 1 | (file[i + k] & 1);
        codes.push_back(c);
    }
    size_t count[128] = {0}, n = 0, most = 0, different = 0;
    for (; n < codes.size() && codes[n] < 128; n++) {
        if (n && codes[n] == 0 && codes[n - 1] == 0) break;     // past the end marker, in a plain area of the picture
        if (++count[codes[n]] == 1) different++;
        most = std::max(most, count[codes[n]]);
    }
    if (n < 10 || !count[0] || different < 6 || most > n * 0.35) return 0;

    // As above: the run has to stand out from the rest of the picture
    size_t after = 1, topBitZero = 1;
    for (size_t k = n + 1; k < codes.size(); k++, after++) topBitZero += codes[k] < 128;
    double usual = std::max(0.5, (double)topBitZero / (after + 1));
    return std::pow(usual, (double)n) < 2e-3 ? n : 0;
}

// ---------- Test 2: RS analysis ----------
// From "Reliable Detection of LSB Steganography in Color and Grayscale Images" (Fridrich, Goljan and Du, 2001).
//
// Take four neighbouring values and nudge the middle two by 1. Mostly that makes the group rougher, because
// neighbouring pixels are alike. There are two ways to nudge: flip() swaps 0-1, 2-3, 4-5... and shift() swaps
// 1-2, 3-4, 5-6... In an untouched photo both ways roughen about the same number of groups. Hiding data only ever
// swaps 0-1, 2-3, 4-5..., so it pulls the two counts apart. How far apart they are tells how much data is hidden.

inline int flip(int v) { return v ^ 1; }
inline int shift(int v) { return ((v + 1) ^ 1) - 1; }
inline int roughness(int a, int b, int c, int d) { return std::abs(a - b) + std::abs(b - c) + std::abs(c - d); }

struct RsCounts {
    double flipGap, shiftGap;   // groups made rougher minus groups made smoother
    double reacted, total;
};

// Part of a picture: one colour, some of its rows, with groups running along rows or down columns
struct Area {
    int channel, top, bottom;
    bool downwards;
};

// With `swapped`, counts as if every lowest bit in the picture had been flipped first
inline RsCounts countGroups(const Picture& p, const Area& area, bool swapped) {
    RsCounts n = {0, 0, 0, 0};
    const int s = swapped ? 1 : 0;
    const int stepX = area.downwards ? 0 : 1, stepY = 1 - stepX;
    const size_t step = ((size_t)stepY * p.width + stepX) * p.channels;
    for (int y = area.top; y + 3 * stepY < area.bottom; y += area.downwards ? 4 : 1) {
        for (int x = 0; x + 3 * stepX < p.width; x += area.downwards ? 1 : 4) {
            const Byte* v = &p.data[((size_t)y * p.width + x) * p.channels + area.channel];
            int a = v[0] ^ s, b = v[step] ^ s, c = v[2 * step] ^ s, d = v[3 * step] ^ s;
            int before = roughness(a, b, c, d);
            int flipped = roughness(a, flip(b), flip(c), d), shifted = roughness(a, shift(b), shift(c), d);
            n.flipGap += (flipped > before) - (flipped < before);
            n.shiftGap += (shifted > before) - (shifted < before);
            n.reacted += flipped != before;
            n.total++;
        }
    }
    return n;
}

// Estimates what share of the values carry hidden bits, from 0 to 1. Returns -1 if there is too little to go on.
inline double estimateShare(const Picture& p, const Area& area) {
    RsCounts now = countGroups(p, area, false), swapped = countGroups(p, area, true);
    if (now.total < 2500 || now.reacted < now.total * 0.3) return -1;
    double d0 = now.flipGap, e0 = now.shiftGap, d1 = swapped.flipGap, e1 = swapped.shiftGap;
    if (d0 < e0 * 0.1) return 1;    // flip() no longer roughens anything: practically every lowest bit is random
    double a = 2 * (d1 + d0), b = e0 - e1 - d1 - 3 * d0, c = d0 - e0, x;
    if (std::fabs(a) < 1e-9) x = std::fabs(b) < 1e-9 ? 0 : -c / b;
    else {
        double root = std::sqrt(std::max(b * b - 4 * a * c, 0.0));
        double x1 = (-b + root) / (2 * a), x2 = (-b - root) / (2 * a);
        x = std::fabs(x1) < std::fabs(x2) ? x1 : x2;
    }
    return std::max(0.0, std::min(1.0, x / (x - 0.5)));
}

// The estimate for all colours together, for the rows from `top` up to `bottom`.
// Real hidden data shows up equally along rows and down columns. Patterns in artwork usually don't, so the lower of the
// two is used. In tests this removed three quarters of the false alarms on icons and screenshots.
inline double hiddenShare(const Picture& p, int top, int bottom) {
    double sum = 0;
    int used = 0;
    for (int c = 0; c < (p.channels >= 3 ? 3 : 1); c++) {
        double along = estimateShare(p, Area{c, top, bottom, false}), down = estimateShare(p, Area{c, top, bottom, true});
        if (along < 0 || down < 0) continue;
        sum += std::min(along, down);
        used++;
    }
    return used ? sum / used : -1;
}

inline std::string percent(double share) { return number((size_t)(share * 100 + 0.5)) + "%"; }

inline void checkHiddenShare(const Picture& p, Report& r) {
    // The limits below come from measurements on real pictures, described in the README
    double whole = hiddenShare(p, 0, p.height);
    int risk = whole >= 0.50 ? 80 : whole >= 0.20 ? 60 : whole >= 0.15 ? 30 : 0;
    if (risk)
        r.add(risk, "RS analysis: about " + percent(whole) + " of the lowest pixel bits look like hidden data"
                        + (risk == 30 ? ", which drawings and smooth skies can also cause" : ""));

    // Most tools fill a picture from its first or last row. A short message then stands out in a thin strip at that end.
    double strip = 0;
    std::string end;
    for (int part = 8; part <= 32; part *= 2) {
        int rows = p.height / part;
        double top = hiddenShare(p, 0, rows), bottom = hiddenShare(p, p.height - rows, p.height);
        if (std::max(top, bottom) <= strip) continue;
        strip = std::max(top, bottom);
        end = top > bottom ? "top" : "bottom";
    }
    int stripRisk = strip <= whole + 0.2 ? 0 : strip >= 0.80 ? 75 : strip >= 0.40 ? 60 : 0;
    if (stripRisk)
        r.add(stripRisk, "RS analysis: the " + end + " rows look about " + percent(strip) + " filled with hidden data, unlike the rest");

    if (risk || stripRisk) return;
    if (whole < 0) r.notChecked("RS analysis: the picture is too small or too plain for a fair estimate");
    else r.note("RS analysis estimates " + percent(whole) + " hidden data. Up to 15% is normal");
}

#endif
