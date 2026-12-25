// What cleaning a picture produces, and the steps that every picture type shares.
#ifndef PHANTIXEL_CLEANING_H
#define PHANTIXEL_CLEANING_H

#include "lowbits.h"
#include <map>
#include <stdexcept>

struct CleanResult {
    Bytes file;                             // the new picture
    std::vector<std::string> leftOut;       // what the original had and the new one doesn't
    std::vector<std::string> changes;       // how the picture itself differs
    std::string problem;                    // why it couldn't be cleaned, or empty

    void leaveOut(const std::string& what) { addOnce(leftOut, what); }
    void change(const std::string& what) { addOnce(changes, what); }

private:
    static void addOnce(std::vector<std::string>& list, const std::string& what) {
        if (std::find(list.begin(), list.end(), what) == list.end()) list.push_back(what);
    }
};

// Thrown when a picture can't be rebuilt. No picture is better than one that only looks clean.
struct PictureError : std::runtime_error {
    explicit PictureError(const std::string& why) : std::runtime_error(why) {}
};

inline PictureError damaged() { return PictureError("the image data is damaged or incomplete"); }

inline void clearHiddenBits(Picture& p) {
    for (Byte& v : p.data) v = withoutLowBit(v);
    if (p.channels != 2 && p.channels != 4) return;
    // A fully see-through pixel still has a colour that nobody sees, which is another place to hide data
    for (size_t i = 0; i < p.data.size(); i += p.channels)
        if (p.data[i + p.channels - 1] == 0) std::fill(&p.data[i], &p.data[i] + p.channels, (Byte)0);
}

// Some pictures number their colours in a list, and store a number for each pixel
struct Colour {
    Byte red, green, blue, solid;           // `solid` is 0 for see-through and 255 for fully visible
};

// Data can be hidden in the lowest bits of the list, in its order, in colours that no pixel uses, or by switching
// between two entries that look alike. So the list is written again: cleared, sorted, and without spares or doubles.
inline void tidyColours(std::vector<Colour>& list, Bytes& pixels) {
    bool used[256] = {false};
    for (Byte p : pixels) used[p] = true;
    const Colour black = {0, 0, 0, 255};
    list.resize(256, black);

    std::map<unsigned, int> place;          // sorted by colour, see-through first
    unsigned key[256] = {0};
    for (int i = 0; i < 256; i++) {
        if (!used[i]) continue;
        const Colour& c = list[i];
        unsigned solid = withoutLowBit(c.solid);
        if (solid) key[i] = solid << 24 | withoutLowBit(c.red) << 16 | withoutLowBit(c.green) << 8 | withoutLowBit(c.blue);
        place[key[i]] = 0;
    }
    list.clear();
    for (std::pair<const unsigned, int>& p : place) {
        p.second = (int)list.size();
        list.push_back(Colour{(Byte)(p.first >> 16), (Byte)(p.first >> 8), (Byte)p.first, (Byte)(p.first >> 24)});
    }
    for (Byte& p : pixels) p = (Byte)place[key[p]];
}

// Colour profiles are left out, because they can hold anything. That only shows if the picture used an unusual one.
inline void noteColourProfile(const Bytes& d, size_t from, size_t to, CleanResult& r) {
    r.leaveOut("a colour profile");
    for (size_t i = from; i < to; i++)
        if (hasText(d, i, "sRGB") || hasText(d, i, std::string("s\0R\0G\0B", 7))) return;
    r.change("Colours may look slightly different without the colour profile");
}

inline void leaveOutExtra(size_t from, size_t to, const std::string& where, CleanResult& r) {
    if (from < to) r.leaveOut(sizeText(to - from) + " " + where);
}

#endif
