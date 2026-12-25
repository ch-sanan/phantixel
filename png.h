// PNG files: a list of named blocks, ending with one called IEND.
#ifndef PHANTIXEL_PNG_H
#define PHANTIXEL_PNG_H

#include "deflate.h"
#include "image_format.h"
#include "inflate.h"
#include <set>

class PngFormat : public ImageFormat {
public:
    std::string name() const { return "PNG"; }
    bool matches(const Bytes& d) const { return hasText(d, 0, "\x89PNG\r\n\x1A\n"); }

    void checkStructure(const Bytes& d, Report& r) const {
        size_t end, badSums = 0, textLeft = 10000000;
        std::vector<Block> blocks = readBlocks(d, end);
        for (const Block& b : blocks) {
            if (checksum(d, b.start - 4, b.length + 4) != be32(d, b.start + b.length)) badSums++;
            if (b.type == "IDAT" || b.type == "fdAT") continue;     // the image data, which readPixels() checks
            Bytes text = unpackText(d, b, textLeft);
            textLeft -= text.size();
            Guess g = text.empty() ? identifyMetadata(d, b.start, b.start + b.length) : identifyMetadata(text, 0, text.size());
            std::string label = "\"" + printable(d, b.start - 4, b.start, 4) + "\" block at byte " + number(b.start);
            if (g.risk) r.add(g.risk, "The " + label + " holds " + g.what);
            else if (b.length && !known().count(b.type)) r.add(10, "The unusual " + label + " holds " + sizeText(b.length) + " that viewers ignore");
        }
        if (!textLeft) r.notChecked("Compressed text: only the first 10 MB was looked at");
        if (badSums) r.add(30, "The checksum is wrong in " + number(badSums) + " block(s), so the file was changed after it was saved");
        if (blocks.empty() || blocks.back().type != "IEND") reportCutShort(r);
        else reportExtra(d, end, d.size(), "after the end of the picture", r);
    }

    bool readPixels(const Bytes& d, Picture& p, Report& r) const {
        size_t end;
        const std::vector<Block> blocks = readBlocks(d, end);
        const Header h(d, blocks);
        if (!h.problem.empty()) {
            r.notChecked("Lowest pixel bits: " + h.problem);
            return false;
        }
        Bytes packed, raw;
        size_t used;
        Inflater::Result result = unpack(d, blocks, h, packed, raw, used);
        if (result == Inflater::TOO_LONG) r.add(60, "The image data unpacks to more than the picture needs");
        else if (result == Inflater::DONE) reportExtra(packed, used, packed.size(), "inside the image data, after the last pixel", r);
        if (result != Inflater::DAMAGED && (h.colour == 3 || h.depth != 8)) {
            r.notChecked(h.colour == 3 ? "Lowest pixel bits: this PNG picks its colours from a numbered list"
                                       : "Lowest pixel bits: only PNGs with 8 bits per colour are supported");
            return false;
        }
        if (result == Inflater::DAMAGED || !readRows(raw, h, Bytes(), p)) {
            r.add(20, "The image data is damaged and can't be unpacked");
            return false;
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
        size_t end, used;
        const std::vector<Block> blocks = readBlocks(d, end);
        const Header h(d, blocks);
        if (!h.problem.empty()) throw PictureError(h.problem);

        Bytes list, seeThrough;             // the numbered colours, and which of them can be seen through
        for (const Block& b : blocks) {
            const Bytes contents = b.type == "PLTE" || b.type == "tRNS" ? Bytes(d.begin() + b.start, d.begin() + b.start + b.length) : Bytes();
            if (b.type == "PLTE") list = contents;
            else if (b.type == "tRNS") seeThrough = contents;
            else leaveOutBlock(d, b, r);
        }
        leaveOutExtra(end, d.size(), "after the end of the picture", r);

        Bytes packed, raw;
        Inflater::Result result = unpack(d, blocks, h, packed, raw, used);
        if (result == Inflater::DAMAGED || !readRows(raw, h, seeThrough, p)) throw damaged();
        if (result == Inflater::TOO_LONG) r.leaveOut("image data after the last pixel");
        else leaveOutExtra(used, packed.size(), "inside the image data, after the last pixel", r);
        if (h.colour == 3 && list.size() < 3) throw damaged();
        for (size_t i = 0; h.colour == 3 && i < list.size() / 3; i++)
            colours.push_back(Colour{list[i * 3], list[i * 3 + 1], list[i * 3 + 2], i < seeThrough.size() ? seeThrough[i] : (Byte)255});
        if (h.depth == 16) r.change("16 bits per colour became 8, because nobody can see the difference");
    }

    struct Block {
        std::string type;
        size_t start, length;       // position and size of the contents
    };

    // Lists the blocks up to IEND. `end` is set to the first byte after them.
    static std::vector<Block> readBlocks(const Bytes& d, size_t& end) {
        std::vector<Block> list;
        end = 8;
        while (end + 12 <= d.size()) {
            size_t length = be32(d, end);
            if (length > d.size() - end - 12) break;
            list.push_back(Block{std::string(d.begin() + end + 4, d.begin() + end + 8), end + 8, length});
            end += 12 + length;
            if (list.back().type == "IEND") break;
        }
        return list;
    }

    struct Header {
        uint64_t width, height;
        int depth, colour, channels;        // `depth` is bits per colour. `colour` is the kind of picture.
        bool interlaced;
        std::string problem;                // why the pixels can't be read, or empty

        Header(const Bytes& d, const std::vector<Block>& blocks) {
            if (blocks.empty() || blocks[0].type != "IHDR" || blocks[0].length < 13) {
                problem = "the PNG header is damaged";
                return;
            }
            const size_t h = blocks[0].start;
            width = be32(d, h);
            height = be32(d, h + 4);
            depth = at(d, h + 8);
            colour = at(d, h + 9);
            interlaced = at(d, h + 12) != 0;
            channels = colour == 0 || colour == 3 ? 1 : colour == 2 ? 3 : colour == 4 ? 2 : colour == 6 ? 4 : 0;
            const bool goodDepth = depth == 8 || (depth == 16 && colour != 3) || ((depth == 1 || depth == 2 || depth == 4) && channels == 1);
            if (!channels || !goodDepth || !width || !height || width > MOST_PIXEL_BYTES || height > MOST_PIXEL_BYTES
                || rawSize() > MOST_PIXEL_BYTES || width * height * channels > MOST_PIXEL_BYTES)
                problem = "the picture is too large, or its header is damaged";
        }

        // An interlaced PNG is sent as 7 pictures of its own, each filling in more pixels of the full one
        struct Pass {
            int startX, startY, stepX, stepY;
        };
        std::vector<Pass> passes() const {
            if (!interlaced) return {{0, 0, 1, 1}};
            return {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
        }
        uint64_t across(const Pass& s) const { return width > (unsigned)s.startX ? (width - s.startX + s.stepX - 1) / s.stepX : 0; }
        uint64_t down(const Pass& s) const { return height > (unsigned)s.startY ? (height - s.startY + s.stepY - 1) / s.stepY : 0; }
        uint64_t rowBytes(const Pass& s) const { return (across(s) * channels * depth + 7) / 8; }
        uint64_t rawSize() const {
            uint64_t total = 0;
            for (const Pass& s : passes())
                if (across(s)) total += (rowBytes(s) + 1) * down(s);
            return total;
        }
    };

    static size_t afterZero(const Bytes& d, size_t i) {
        while (at(d, i)) i++;
        return i + 1;
    }

    // Two kinds of text block can be compressed. Returns their text unpacked, or nothing if this block isn't one of those.
    // `most` limits the size, because a few bytes can unpack into gigabytes.
    static Bytes unpackText(const Bytes& d, const Block& b, size_t most) {
        Bytes text;
        if (b.type != "zTXt" && b.type != "iTXt") return text;
        size_t i = afterZero(d, b.start);                               // both begin with a title that ends in a zero
        if (b.type == "zTXt") i += 1;                                   // then comes 1 byte for the method
        else if (at(d, i) == 1) i = afterZero(d, afterZero(d, i + 2));  // or 2 bytes, the language and a translated title
        else return text;
        Inflater(d, i + 2).run(text, most);                             // the first 2 bytes only describe the compression
        return text;
    }

    // The blocks in the PNG standard, plus ones that common programs are known to write
    static const std::set<std::string>& known() {
        static const std::set<std::string> list = {
            "IHDR", "PLTE", "IDAT", "IEND", "cHRM", "gAMA", "iCCP", "sBIT", "sRGB", "cICP", "mDCV", "cLLI", "bKGD",
            "hIST", "tRNS", "eXIf", "pHYs", "sPLT", "tIME", "tEXt", "zTXt", "iTXt", "acTL", "fcTL", "fdAT", "oFFs",
            "pCAL", "sCAL", "sTER", "iDOT", "vpAg", "caNv", "orNT", "CgBI"};
        return list;
    }

    // CRC-32, the checksum at the end of every PNG block
    static unsigned checksum(const Bytes& d, size_t from, size_t length) {
        static unsigned table[256] = {0};
        if (!table[1]) {
            for (unsigned i = 0; i < 256; i++) {
                unsigned c = i;
                for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320u : c >> 1;
                table[i] = c;
            }
        }
        unsigned c = 0xFFFFFFFFu;
        for (size_t i = from; i < from + length; i++) c = table[(c ^ d[i]) & 0xFF] ^ c >> 8;
        return c ^ 0xFFFFFFFFu;
    }

    // Unpacks the image data. `used` is set to how much of `packed` was needed.
    static Inflater::Result unpack(const Bytes& d, const std::vector<Block>& blocks, const Header& h, Bytes& packed, Bytes& raw, size_t& used) {
        for (const Block& b : blocks)
            if (b.type == "IDAT") packed.insert(packed.end(), d.begin() + b.start, d.begin() + b.start + b.length);
        Inflater unpacker(packed, 2);                       // the first 2 bytes only describe the compression
        const Inflater::Result result = unpacker.run(raw, (size_t)h.rawSize());
        used = std::min(unpacker.position() + 4, packed.size());    // a 4-byte checksum follows
        return raw.size() < h.rawSize() ? Inflater::DAMAGED : result;
    }

    // Turns the unpacked rows into pixels with 8 bits per colour. If `seeThrough` names a colour, that becomes a
    // transparency channel. Numbered colours keep their numbers.
    static bool readRows(Bytes& raw, const Header& h, const Bytes& seeThrough, Picture& p) {
        const bool keyed = (h.colour == 0 || h.colour == 2) && seeThrough.size() >= (size_t)h.channels * 2;
        p.width = (int)h.width;
        p.height = (int)h.height;
        p.channels = h.channels + keyed;
        p.data.assign((size_t)(h.width * h.height * p.channels), 0);
        size_t start = 0;
        for (const Header::Pass& s : h.passes()) {
            const size_t across = (size_t)h.across(s), down = across ? (size_t)h.down(s) : 0, rowBytes = (size_t)h.rowBytes(s);
            if (!removeFilters(raw, start, rowBytes, down, std::max(1, h.channels * h.depth / 8))) return false;
            for (size_t y = 0; y < down; y++, start += rowBytes + 1)
                for (size_t x = 0; x < across; x++) {
                    Byte* out = &p.data[((s.startY + y * s.stepY) * p.width + s.startX + x * s.stepX) * p.channels];
                    bool match = keyed;
                    for (int c = 0; c < h.channels; c++) {
                        const size_t i = x * h.channels + c;
                        const Byte* row = &raw[start + 1];
                        int v = h.depth == 8 ? row[i] : h.depth == 16 ? row[i * 2] << 8 | row[i * 2 + 1]
                                              : row[i * h.depth / 8] >> (8 - h.depth - i * h.depth % 8) & ((1 << h.depth) - 1);
                        match = match && v == (int)be16(seeThrough, c * 2);
                        if (h.depth == 16) v >>= 8;
                        else if (h.depth < 8 && h.colour == 0) v = v * 255 / ((1 << h.depth) - 1);
                        out[c] = (Byte)v;
                    }
                    if (keyed) out[h.channels] = match ? 0 : 255;
                }
        }
        return true;
    }

    // PNG stores each row as the difference from its neighbours. There are 5 ways to guess a value from the ones to
    // the left, above, and above left.
    static int guess(int kind, int left, int up, int corner) {
        if (kind == 1) return left;
        if (kind == 2) return up;
        if (kind == 3) return (left + up) / 2;
        if (kind != 4) return 0;
        int toLeft = std::abs(up - corner), toUp = std::abs(left - corner), toCorner = std::abs(left + up - 2 * corner);
        return toLeft <= toUp && toLeft <= toCorner ? left : toUp <= toCorner ? up : corner;
    }

    // Adds the differences back up, in place. `back` is the distance to the same colour in the pixel on the left.
    static bool removeFilters(Bytes& raw, size_t start, size_t rowBytes, size_t rows, size_t back) {
        for (size_t y = 0; y < rows; y++) {
            Byte* row = &raw[start + y * (rowBytes + 1)] + 1;
            const Byte* above = y ? row - rowBytes - 1 : nullptr;
            const int kind = row[-1];
            if (kind > 4) return false;
            if (!kind) continue;
            for (size_t x = 0; x < rowBytes; x++)
                row[x] = (Byte)(row[x] + guess(kind, x >= back ? row[x - back] : 0, above ? above[x] : 0, above && x >= back ? above[x - back] : 0));
        }
        return true;
    }

    // Says what is left out of the new file. The image data and the end marker are written afresh.
    static void leaveOutBlock(const Bytes& d, const Block& b, CleanResult& r) {
        const std::string& t = b.type;
        if (t == "tEXt" || t == "zTXt" || t == "iTXt") r.leaveOut("text notes");
        else if (t == "eXIf") r.leaveOut("camera information");
        else if (t == "tIME") r.leaveOut("the time of the last change");
        else if (t == "iCCP") noteColourProfile(d, b.start, b.start + b.length, r);
        else if (t == "acTL") r.change("Only the first picture of the animation was kept");
        else if (!known().count(t)) r.leaveOut("an unusual \"" + printable(d, b.start - 4, b.start, 4) + "\" block");
        else if (t == "gAMA" && std::abs((int)be32(d, b.start) - 45455) > 1000)     // the usual brightness curve
            r.change("Brightness may look slightly different, because the picture asked for an unusual curve");
    }

    static void put32(Bytes& out, unsigned v) {
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back((Byte)(v >> shift));
    }

    static void putBlock(Bytes& out, const std::string& type, const Bytes& contents) {
        put32(out, (unsigned)contents.size());
        out.insert(out.end(), type.begin(), type.end());
        out.insert(out.end(), contents.begin(), contents.end());
        put32(out, checksum(out, out.size() - contents.size() - 4, contents.size() + 4));
    }

    // `colours` is empty unless the pixels are numbers from that list
    static void write(const Picture& p, const std::vector<Colour>& colours, Bytes& out) {
        static const char start[] = "\x89PNG\r\n\x1A\n";
        static const Byte kinds[] = {0, 0, 4, 2, 6};
        out.assign(start, start + 8);
        Bytes header, list, solid, packed;
        put32(header, p.width);
        put32(header, p.height);
        header.push_back(8);
        header.push_back(colours.empty() ? kinds[p.channels] : (Byte)3);
        header.resize(13, 0);
        putBlock(out, "IHDR", header);
        for (const Colour& c : colours) {
            for (Byte v : {c.red, c.green, c.blue}) list.push_back(v);
            if (c.solid < 255) solid.resize(list.size() / 3, 255), solid.back() = c.solid;
        }
        if (!colours.empty()) putBlock(out, "PLTE", list);
        if (!solid.empty()) putBlock(out, "tRNS", solid);

        const Bytes rows = addFilters(p, !colours.empty());
        packed.push_back(0x78);
        packed.push_back(0x9C);
        Deflater(packed).run(rows);
        unsigned a = 1, b = 0;              // Adler-32, the checksum that follows the image data
        for (size_t i = 0; i < rows.size(); i++) {
            a += rows[i];
            b += a;
            if (i % 5000 == 0) a %= 65521, b %= 65521;
        }
        put32(packed, b % 65521 << 16 | a % 65521);
        putBlock(out, "IDAT", packed);
        putBlock(out, "IEND", Bytes());
    }

    // Tries all 5 ways on each row and keeps the one with the smallest differences, because that packs best
    static Bytes addFilters(const Picture& p, bool numbered) {
        const size_t rowBytes = (size_t)p.width * p.channels, back = p.channels;
        Bytes rows, attempt(rowBytes), best;
        rows.reserve((rowBytes + 1) * p.height);
        for (int y = 0; y < p.height; y++) {
            const Byte* row = &p.data[y * rowBytes];
            const Byte* above = y ? row - rowBytes : nullptr;
            size_t smallest = (size_t)-1;
            int chosen = 0;
            for (int kind = 0; kind < (numbered ? 1 : 5); kind++) {     // colour numbers have no meaningful difference
                size_t size = 0;
                for (size_t x = 0; x < rowBytes && size < smallest; x++) {      // stops once it can't win any more
                    attempt[x] = (Byte)(row[x] - guess(kind, x >= back ? row[x - back] : 0, above ? above[x] : 0, above && x >= back ? above[x - back] : 0));
                    size += std::abs((int)(signed char)attempt[x]);
                }
                if (size >= smallest) continue;
                smallest = size;
                chosen = kind;
                best = attempt;
            }
            rows.push_back((Byte)chosen);
            rows.insert(rows.end(), best.begin(), best.end());
        }
        return rows;
    }
};

#endif
