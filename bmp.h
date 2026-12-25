// BMP files: a header, then the plain pixels.
#ifndef PHANTIXEL_BMP_H
#define PHANTIXEL_BMP_H

#include "image_format.h"

class BmpFormat : public ImageFormat {
public:
    std::string name() const { return "BMP"; }
    bool matches(const Bytes& d) const { return hasText(d, 0, "BM") && le32(d, 14) >= 12 && le32(d, 14) <= 200; }

    void checkStructure(const Bytes& d, Report& r) const {
        Header h(d);
        if (!h.valid) {
            r.add(20, "The BMP header doesn't make sense, so the file is damaged");
            return;
        }
        if (h.pixels > h.tablesEnd) reportExtra(d, h.tablesEnd, h.pixels, "between the header and the pixels", r);
        if (h.end > d.size()) reportCutShort(r);
        else reportExtra(d, (size_t)h.end, d.size(), "after the last pixel", r);

        // Byte 54 is where Stego Password Vault always starts, even if a longer header or a list of colours is there
        const bool numbered = h.bits <= 8;
        if (lowBitsAreEmpty(d, 54, std::min(numbered ? h.tablesEnd : (size_t)h.end, d.size()))) return;
        size_t n = std::max(scrambledTextLength(d, 54), numbered ? 0 : scrambledTextLength(d, h.pixels));
        if (n) r.add(90, "The lowest bits hold about " + number(n) + " characters of scrambled text, stored the way Stego Password Vault does it");
    }

    bool readPixels(const Bytes& d, Picture& p, Report& r) const {
        Header h(d);
        if (!h.valid || h.end > d.size()) {
            r.notChecked("Lowest pixel bits: the file is damaged");
            return false;
        }
        bool grey = h.bits == 8 && h.greyTable;
        if (h.packed || !(h.bits == 24 || h.bits == 32 || grey)) {
            r.notChecked("Lowest pixel bits: only plain 24-bit, 32-bit and grey BMPs are supported");
            return false;
        }
        p.width = h.width;
        p.height = h.height;
        p.channels = grey ? 1 : 3;
        p.data.reserve((size_t)p.width * p.height * p.channels);
        for (int y = 0; y < h.height; y++) {
            size_t row = h.pixels + (size_t)h.rowBytes * (h.topFirst ? y : h.height - 1 - y);
            for (int x = 0; x < h.width; x++) {
                size_t i = row + (size_t)x * h.bits / 8;
                for (int c = p.channels - 1; c >= 0; c--) p.data.push_back(d[i + c]);   // BMP stores blue first
            }
        }
        return true;
    }

    std::unique_ptr<Cover> openCover(const Bytes& d) const {
        CleanResult ignored;
        Picture p;
        std::vector<Colour> colours;
        readAll(d, p, colours, ignored);
        return std::unique_ptr<Cover>(new PixelCover(p, colours, write));
    }

protected:
    void rebuild(const Bytes& d, CleanResult& r) const {
        Picture p;
        std::vector<Colour> colours;
        readAll(d, p, colours, r);
        if (!colours.empty()) {
            tidyColours(colours, p.data);
            r.change("The list of colours was sorted and its lowest bits were cleared");
        } else {
            clearHiddenBits(p);
            noteClearedBits(r);
        }
        write(p, colours, r.file);
    }

private:
    // Reads the whole picture. `colours` stays empty unless the pixels are numbers from a list.
    static void readAll(const Bytes& d, Picture& p, std::vector<Colour>& colours, CleanResult& r) {
        const Header h(d);
        if (!h.valid || h.end > d.size()) throw damaged();
        if (h.method != 0 && h.method != 3 && h.method != 6) throw PictureError("compressed BMPs are not supported");
        if (h.pixels > h.tablesEnd) leaveOutExtra(h.tablesEnd, h.pixels, "between the header and the pixels", r);
        if (h.end > h.pixels + h.rowBytes * h.height) noteColourProfile(d, h.pixels, (size_t)h.end, r);
        leaveOutExtra((size_t)h.end, d.size(), "after the last pixel", r);

        p.width = h.width;
        p.height = h.height;
        p.channels = h.bits <= 8 ? 1 : 3;
        if ((uint64_t)p.width * p.height * p.channels > MOST_PIXEL_BYTES) throw PictureError("the picture is too large");
        p.data.reserve((size_t)p.width * p.height * p.channels);
        bool seeThrough = false;
        for (int y = 0; y < h.height; y++) {
            const size_t row = h.pixels + (size_t)h.rowBytes * (h.topFirst ? y : h.height - 1 - y);
            for (int x = 0; x < h.width; x++) {
                if (h.bits <= 8) {                      // a number from the list of colours
                    const int shift = 8 - h.bits - x * h.bits % 8;
                    p.data.push_back((Byte)(d[row + (size_t)x * h.bits / 8] >> shift & ((1 << h.bits) - 1)));
                    continue;
                }
                const size_t i = row + (size_t)x * (h.bits / 8);
                const unsigned v = h.bits == 16 ? le16(d, i) : le32(d, i);
                for (int c = 0; c < 3; c++) p.data.push_back(h.bits == 24 ? d[i + 2 - c] : part(v, h.masks[c]));
                seeThrough = seeThrough || (h.bits == 32 && h.masks[3] && part(v, h.masks[3]) != 255);
            }
        }

        if (h.bits <= 8) {
            const int size = h.old ? 3 : 4;
            for (size_t i = h.tablesStart; i + size <= h.tablesEnd && colours.size() < 256; i += size)
                colours.push_back(Colour{d[i + 2], d[i + 1], d[i], 255});
            if (colours.empty()) colours.push_back(Colour{0, 0, 0, 255});
        }
        if (seeThrough) r.change("Transparency was removed");
    }

    // Takes one colour out of a pixel. The mask says which bits belong to it.
    static Byte part(unsigned pixel, unsigned mask) {
        if (!mask) return 0;
        while (!(mask & 1)) mask >>= 1, pixel >>= 1;
        return (Byte)((uint64_t)(pixel & mask) * 255 / mask);
    }

    static void put(Bytes& out, unsigned v, int size) {
        for (int k = 0; k < size; k++) out.push_back((Byte)(v >> 8 * k));
    }

    static void write(const Picture& p, const std::vector<Colour>& colours, Bytes& out) {
        const size_t used = (size_t)p.width * p.channels, rowBytes = (used + 3) / 4 * 4;
        const size_t pixels = 54 + colours.size() * 4, size = pixels + rowBytes * p.height;
        out.reserve(size);
        out.push_back('B');
        out.push_back('M');
        put(out, (unsigned)size, 4);
        put(out, 0, 4);
        put(out, (unsigned)pixels, 4);
        put(out, 40, 4);
        put(out, p.width, 4);
        put(out, p.height, 4);
        put(out, 1, 2);
        put(out, 8 * p.channels, 2);
        put(out, 0, 4);
        put(out, (unsigned)(rowBytes * p.height), 4);
        put(out, 3780, 4);                  // 96 dots per inch
        put(out, 3780, 4);
        put(out, (unsigned)colours.size(), 4);
        put(out, 0, 4);
        for (const Colour& c : colours) {
            for (Byte v : {c.blue, c.green, c.red}) out.push_back(v);
            out.push_back(0);
        }
        for (int y = p.height - 1; y >= 0; y--) {
            const Byte* row = &p.data[y * used];
            for (size_t x = 0; x < used; x++) out.push_back(p.channels == 1 ? row[x] : row[x / 3 * 3 + 2 - x % 3]);
            out.resize(out.size() + rowBytes - used, 0);
        }
    }

    struct Header {
        bool valid, old, topFirst, packed, greyTable;
        int width, height, bits;
        unsigned method;                // how the pixels are stored
        unsigned masks[4];              // which bits of a pixel are red, green, blue and transparency
        uint64_t rowBytes, end;         // `end` is the first byte after everything the header describes
        size_t tablesStart, tablesEnd, pixels;

        explicit Header(const Bytes& d) : valid(false) {
            size_t size = le32(d, 14);
            old = size == 12;      // the first version of the header, from 1987
            int64_t w = old ? (int64_t)le16(d, 18) : (int32_t)le32(d, 18);
            int64_t h = old ? (int64_t)le16(d, 20) : (int32_t)le32(d, 22);
            topFirst = h < 0;           // normally the bottom row is stored first
            if (topFirst) h = -h;
            bits = le16(d, old ? 24 : 28);
            pixels = le32(d, 10);
            if (w <= 0 || h <= 0 || w > 1000000 || h > 1000000 || bits < 1 || bits > 32 || pixels < 14 + size || pixels > d.size()) return;
            width = (int)w;
            height = (int)h;
            method = old ? 0 : le32(d, 30);
            packed = method == 1 || method == 2;

            uint64_t colours = old ? 0 : le32(d, 46);
            if (!colours && bits <= 8) colours = (uint64_t)1 << bits;
            const uint64_t maskBytes = size == 40 ? (method == 3 ? 12 : method == 6 ? 16 : 0) : 0;
            uint64_t tables = 14 + size + maskBytes + colours * (old ? 3 : 4);
            tablesEnd = (size_t)std::min(tables, (uint64_t)d.size());
            tablesStart = (size_t)std::min(14 + size + maskBytes, (uint64_t)d.size());
            greyTable = !old;
            for (int i = 0; i < 256; i++)
                for (int c = 0; c < 3; c++) greyTable = greyTable && (int)at(d, 14 + size + i * 4 + c) == i;

            const bool given = method == 3 || method == 6;
            for (int i = 0; i < 4; i++) {
                static const unsigned usual16[] = {0x7C00, 0x03E0, 0x001F, 0}, usual32[] = {0xFF0000, 0xFF00, 0xFF, 0};
                masks[i] = !given ? (bits == 16 ? usual16 : usual32)[i] : i < 3 || size >= 56 || method == 6 ? le32(d, 54 + i * 4) : 0;
            }
            if (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16 && bits != 24 && bits != 32) return;

            rowBytes = ((uint64_t)w * bits + 31) / 32 * 4;
            end = pixels + (packed ? le32(d, 34) : rowBytes * h);
            if (size >= 124 && (hasText(d, 70, "DEBM") || hasText(d, 70, "KNIL")))      // a colour profile follows
                end = std::max(end, 14 + (uint64_t)le32(d, 126) + le32(d, 130));
            valid = rowBytes * h <= MOST_PIXEL_BYTES;
        }
    };
};

#endif
