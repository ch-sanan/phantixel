// GIF files: a list of blocks, ending with the byte 3B.
#ifndef PHANTIXEL_GIF_H
#define PHANTIXEL_GIF_H

#include "image_format.h"
#include "lzw.h"

class GifFormat : public ImageFormat {
public:
    std::string name() const { return "GIF"; }
    bool matches(const Bytes& d) const { return hasText(d, 0, "GIF87a") || hasText(d, 0, "GIF89a"); }

    void checkStructure(const Bytes& d, Report& r) const {
        size_t i = 13 + tableSize(at(d, 10));
        while (i < d.size()) {
            int kind = d[i];
            if (kind == 0x3B) {
                reportExtra(d, i + 1, d.size(), "after the end of the picture", r);
                return;
            }
            if (kind == 0x21) {             // extra information, such as a comment
                Bytes body;
                size_t next = readPieces(d, i + 2, &body);
                int label = at(d, i + 1);
                bool xmp = hasText(body, 0, "XMP Data");
                if (label == 0xFE || label == 0xFF) {
                    Guess g = xmp ? scriptIn(body, 0, body.size()) : identifyMetadata(body, 0, body.size());
                    if (g.risk) r.add(g.risk, "The information block at byte " + number(i) + " holds " + g.what);
                }
                i = next;
            } else if (kind == 0x2C) {      // a picture
                i = readPieces(d, i + 11 + tableSize(at(d, i + 9)), nullptr);
            } else if (kind == 0) {         // stray zeros are common and harmless
                i++;
            } else {
                reportExtra(d, i, d.size(), "where the next GIF block should start", r);
                return;
            }
        }
        reportCutShort(r);
    }

    bool readPixels(const Bytes&, Picture&, Report& r) const {
        r.notChecked("Lowest pixel bits: GIFs pick their colours from a numbered list, so this test doesn't apply");
        return false;
    }

    std::unique_ptr<Cover> openCover(const Bytes&) const {
        throw PictureError("a GIF has at most 256 colours, so changes would show. Use a PNG, JPG or BMP");
    }

protected:
    void rebuild(const Bytes& d, CleanResult& r) const {
        r.file.assign(d.begin(), d.begin() + std::min(d.size(), (size_t)10));
        if (r.file.size() < 10) throw damaged();
        r.file[4] = '9';                    // the version that allows animation and see-through pixels
        r.file.push_back(0x70);             // each picture brings its own list of colours
        r.file.push_back(0);
        r.file.push_back(0);
        const std::vector<Colour> shared = readColours(d, 13, at(d, 10));
        size_t i = 13 + tableSize(at(d, 10)), pictures = 0;
        uint64_t left = MOST_PIXEL_BYTES;
        bool repeats = false;               // whether the original's note about repeating was found
        Bytes timing;                       // how long the next picture is shown, and which colour is see-through
        for (; i < d.size() && d[i] != 0x3B;) {
            const int kind = d[i];
            if (kind == 0x21) {
                Bytes body;
                const size_t next = readPieces(d, i + 2, &body);
                const int label = at(d, i + 1);
                if (label == 0xF9 && body.size() >= 4) timing.assign(body.begin(), body.begin() + 4);
                else if (label == 0xFF && hasText(body, 0, "NETSCAPE2.0") && body.size() >= 14 && !repeats) {
                    repeats = true;
                    r.file.insert(r.file.end(), {0x21, 0xFF, 11});
                    r.file.insert(r.file.end(), body.begin(), body.begin() + 11);
                    r.file.insert(r.file.end(), {3, 1, body[12], body[13], 0});         // how often to repeat
                } else r.leaveOut(label == 0xFE ? "comments" : "an information block");
                i = next;
            } else if (kind == 0x2C) {
                if (le16(d, i + 1) >= le16(d, 6) || le16(d, i + 3) >= le16(d, 8)) {
                    r.leaveOut("a picture outside the visible area");
                    i = readPieces(d, i + 11 + tableSize(at(d, i + 9)), nullptr);
                } else {
                    i = rebuildPicture(d, i, shared, timing, left, r);
                    pictures++;
                }
                timing.clear();
            } else if (kind == 0) i++;
            else break;                     // not a GIF block, so the picture has ended
        }
        if (!pictures) throw damaged();
        leaveOutExtra(at(d, i) == 0x3B ? i + 1 : i, d.size(), "after the end of the picture", r);
        r.file.push_back(0x3B);
        r.change("The lists of colours were sorted and their lowest bits were cleared");
    }

private:
    static std::vector<Colour> readColours(const Bytes& d, size_t i, int flags) {
        std::vector<Colour> list;
        for (size_t k = 0; k + 3 <= tableSize(flags); k += 3)
            list.push_back(Colour{(Byte)at(d, i + k), (Byte)at(d, i + k + 1), (Byte)at(d, i + k + 2), 255});
        return list;
    }

    // Unpacks one picture and writes it again. Returns the position after it.
    static size_t rebuildPicture(const Bytes& d, size_t i, const std::vector<Colour>& shared, const Bytes& timing, uint64_t& left, CleanResult& r) {
        const uint64_t count = (uint64_t)le16(d, i + 5) * le16(d, i + 7);
        if (!count) throw damaged();
        if (count > left) throw PictureError("the picture is too large");
        left -= count;
        const int flags = at(d, i + 9);
        std::vector<Colour> colours = flags & 0x80 ? readColours(d, i + 10, flags) : shared;
        if (colours.empty()) throw damaged();
        Bytes packed, pixels;
        const size_t data = i + 10 + tableSize(flags), after = readPieces(d, data + 1, &packed);
        if (!unpackLzw(packed, at(d, data), (size_t)count, pixels)) throw damaged();

        colours.resize(256, Colour{0, 0, 0, 255});
        if (!timing.empty() && timing[0] & 1) colours[timing[3]].solid = 0;
        tidyColours(colours, pixels);
        const bool seeThrough = colours[0].solid == 0;      // see-through is sorted first
        if (!timing.empty()) {
            const Byte rule = (Byte)((timing[0] & 0x1C) | seeThrough);      // what to do with the picture before the next one
            r.file.insert(r.file.end(), {0x21, 0xF9, 4, rule, timing[1], timing[2], 0, 0});
        }

        int bits = 2;
        while (1u << bits < colours.size()) bits++;
        colours.resize((size_t)1 << bits, Colour{0, 0, 0, 255});
        r.file.insert(r.file.end(), d.begin() + i, d.begin() + i + 9);      // its place and size
        r.file.push_back((Byte)(0x80 | (flags & 0x40) | (bits - 1)));       // 0x40 means its rows are not in order
        for (const Colour& c : colours)
            for (Byte v : {c.red, c.green, c.blue}) r.file.push_back(v);
        r.file.push_back((Byte)bits);
        const Bytes repacked = packLzw(pixels, bits);
        for (size_t k = 0; k < repacked.size(); k += 255) {
            const size_t n = std::min(repacked.size() - k, (size_t)255);
            r.file.push_back((Byte)n);
            r.file.insert(r.file.end(), repacked.begin() + k, repacked.begin() + k + n);
        }
        r.file.push_back(0);
        return after;
    }

    static size_t tableSize(int flags) { return flags & 0x80 ? (size_t)3 << ((flags & 7) + 1) : 0; }

    // GIF splits data into pieces of up to 255 bytes, each starting with its size. A size of 0 ends the list.
    // at() gives 0 past the end of the file, so this always stops.
    static size_t readPieces(const Bytes& d, size_t i, Bytes* out) {
        while (size_t n = at(d, i)) {
            if (out) out->insert(out->end(), d.begin() + std::min(i + 1, d.size()), d.begin() + std::min(i + 1 + n, d.size()));
            i += 1 + n;
        }
        return i + 1;
    }
};

#endif
