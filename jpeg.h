// Takes a JPG apart and writes it again as a new file.
//
// A JPG doesn't store pixels. It cuts the picture into blocks of 8 by 8, and stores 64 numbers for each block that say
// how much of each wave pattern it contains. Those numbers are read and written here without turning them into pixels,
// so no quality is lost on the way.
#ifndef PHANTIXEL_JPEG_H
#define PHANTIXEL_JPEG_H

#include "cleaning.h"
#include "huffman.h"
#include <cstdint>
#include <random>

class Jpeg {
public:
    explicit Jpeg(const Bytes& d) : in(d), next(0), buffer(0), have(0), end(0) {
        readAll();
        emptyUnseenBlocks();
    }

    size_t endOfPicture() const { return end; }     // the first byte after the end marker

    // Tools such as Steghide and Jsteg hide data in the lowest bit of these numbers. For every number from 2 up (or -2
    // down) that bit is replaced by a random one. Doing the same to 1 would visibly add noise, so 1 in 16 of those
    // becomes 0 instead. That shifts everything after it, because these tools skip zeros when they count their place.
    void clearHiddenBits(std::mt19937& dice) {
        for (Part& p : parts)
            for (int16_t& v : p.numbers) {
                if (!v) continue;
                int size = std::abs(v);
                unsigned roll = dice();
                size = size > 1 ? (size & ~1) | (roll & 1) : roll % 16 ? 1 : 0;
                v = (int16_t)(v < 0 ? -size : size);
            }
    }

    // Every number that is at least 2, or at most -2, leaving out the first of each block. That one sets the brightness
    // of the whole block, so a change would show.
    std::vector<int16_t*> numbersFromTwo() {
        std::vector<int16_t*> list;
        for (Part& p : parts)
            for (size_t i = 0; i < p.numbers.size(); i++)
                if (i % 64 && std::abs(p.numbers[i]) > 1) list.push_back(&p.numbers[i]);
        return list;
    }

    // `turn` is how the picture must be turned to be upright (1 means not at all), as cameras note it
    Bytes write(int turn) const;

private:
    struct Part {                           // brightness, or one of the two colour layers
        int id, across, down, scale;        // `across` and `down` are blocks per group. `scale` is the table it uses.
        int wide, high;                     // blocks that are visible
        int rowLength, rows;                // blocks that are stored, which fills up the last group
        std::vector<int16_t> numbers;
        int previous;                       // the last block's first number, because only the difference is stored
        bool seen;
    };

    struct Table {
        int count[17];
        Byte value[256];
        bool set;
    };

    struct Scan {
        std::vector<Part*> parts;
        std::vector<int> firstTable, otherTable;    // codes for each block's first number, and for the other 63
        int from, to, high, low;                    // the part of each block, and the bits, that this scan adds
    };

    const Bytes& in;
    size_t next;
    unsigned buffer;
    int have;
    size_t end;

    int width, height, groupsWide, groupsHigh;
    bool progressive;               // sends the whole picture roughly first, then adds detail
    int adobe;                      // how Adobe programs note the kind of colours, or -1
    bool jfif;
    std::vector<Part> parts;
    std::vector<int> scales[4];     // how coarsely each of the 64 numbers was rounded
    Table tables[2][4];
    int restartEvery, blocksToSkip;

    // ---------- Reading ----------

    int bit() {
        if (!have) {
            if (next >= in.size()) throw damaged();
            buffer = in[next++];
            if (buffer == 0xFF && at(in, next++) != 0) throw damaged();     // a marker, so the image data ended too soon
            have = 8;
        }
        return buffer >> --have & 1;
    }

    int bits(int count) {
        int v = 0;
        while (count--) v = v << 1 | bit();
        return v;
    }

    // Numbers are stored with their size in bits. The smaller half of each size stands for the negative numbers.
    int signedBits(int size) {
        if (!size) return 0;
        int v = bits(size);
        return v < 1 << (size - 1) ? v - (1 << size) + 1 : v;
    }

    int decode(const Table& t) {
        if (!t.set) throw damaged();
        int code = 0, first = 0, index = 0;
        for (int length = 1; length <= 16; length++) {
            code |= bit();
            if (code - t.count[length] < first) return t.value[index + code - first];
            index += t.count[length];
            first = (first + t.count[length]) * 2;
            code *= 2;
        }
        throw damaged();
    }

    static int16_t checked(int v) {
        if (v < -32767 || v > 32767) throw damaged();
        return (int16_t)v;
    }

    void readAll() {
        progressive = jfif = false;
        adobe = -1;
        width = height = restartEvery = 0;
        for (Table* row : {tables[0], tables[1]})
            for (int i = 0; i < 4; i++) row[i].set = false;

        next = 2;
        while (next + 1 < in.size()) {
            if (in[next] != 0xFF || in[next + 1] == 0xFF) {     // not a marker yet
                next++;
                continue;
            }
            int kind = in[next + 1];
            next += 2;
            if (kind == 0xD9) break;
            if (kind <= 0x01 || (kind >= 0xD0 && kind <= 0xD8)) continue;
            size_t body = next + 2, after = next + be16(in, next);
            if (after < body || after > in.size()) throw damaged();
            next = after;
            if (kind == 0xDB) readScales(body, after);
            else if (kind == 0xC4) readTables(body, after);
            else if (kind == 0xDD) restartEvery = be16(in, body);
            else if (kind >= 0xC0 && kind <= 0xC2) readLayout(body, after, kind == 0xC2);
            else if (kind >= 0xC3 && kind <= 0xCF) throw PictureError("this rare kind of JPG is not supported");
            else if (kind == 0xE0 && hasText(in, body, "JFIF")) jfif = true;
            else if (kind == 0xEE && hasText(in, body, "Adobe") && after - body >= 12) adobe = at(in, body + 11);
            else if (kind == 0xDA) readScan(body, after);
        }
        end = std::min(next, in.size());
        if (parts.empty()) throw damaged();
        for (const Part& p : parts)
            if (!p.seen) throw damaged();
    }

    void readScales(size_t i, size_t to) {
        while (i < to) {
            int wideNumbers = at(in, i) >> 4, slot = at(in, i) & 15;
            i++;
            if (wideNumbers > 1 || slot > 3 || i + 64 * (wideNumbers + 1) > to) throw damaged();
            scales[slot].clear();
            for (int k = 0; k < 64; k++, i += wideNumbers + 1) {
                scales[slot].push_back(wideNumbers ? be16(in, i) : at(in, i));
                if (!scales[slot].back()) throw damaged();
            }
        }
    }

    void readTables(size_t i, size_t to) {
        while (i < to) {
            int kind = at(in, i) >> 4, slot = at(in, i) & 15, total = 0, left = 1;
            if (kind > 1 || slot > 3 || i + 17 > to) throw damaged();
            Table& t = tables[kind][slot];
            t.count[0] = 0;
            for (int length = 1; length <= 16; length++) {
                total += t.count[length] = at(in, i + length);
                left = left * 2 - t.count[length];
                if (left < 0) throw damaged();
            }
            i += 17;
            if (total > 256 || i + total > to) throw damaged();
            std::copy(in.begin() + i, in.begin() + i + total, t.value);
            t.set = true;
            i += total;
        }
    }

    void readLayout(size_t i, size_t to, bool isProgressive) {
        if (!parts.empty() || to - i < 6) throw damaged();
        if (in[i] != 8) throw PictureError("only JPGs with 8 bits per colour are supported");
        progressive = isProgressive;
        height = be16(in, i + 1);
        width = be16(in, i + 3);
        int count = in[i + 5], mostAcross = 1, mostDown = 1;
        if (!width || !height || count < 1 || count > 4 || to - i < 6 + (size_t)count * 3) throw damaged();
        for (int k = 0; k < count; k++) {
            Part p = Part();
            p.id = in[i + 6 + k * 3];
            p.across = in[i + 7 + k * 3] >> 4;
            p.down = in[i + 7 + k * 3] & 15;
            p.scale = in[i + 8 + k * 3];
            if (p.across < 1 || p.across > 4 || p.down < 1 || p.down > 4 || p.scale > 3) throw damaged();
            mostAcross = std::max(mostAcross, p.across);
            mostDown = std::max(mostDown, p.down);
            parts.push_back(p);
        }
        groupsWide = (width + 8 * mostAcross - 1) / (8 * mostAcross);
        groupsHigh = (height + 8 * mostDown - 1) / (8 * mostDown);
        uint64_t total = 0;
        for (Part& p : parts) {
            p.wide = ((width * p.across + mostAcross - 1) / mostAcross + 7) / 8;
            p.high = ((height * p.down + mostDown - 1) / mostDown + 7) / 8;
            p.rowLength = groupsWide * p.across;
            p.rows = groupsHigh * p.down;
            total += (uint64_t)p.rowLength * p.rows * 64;
        }
        // Every block of 64 numbers takes up at least one bit, so a small file can't really be a huge picture
        if (total > 200000000 || total / (64 * 8) > in.size()) throw PictureError("the picture is too large, or its header is damaged");
        for (Part& p : parts) p.numbers.assign((size_t)p.rowLength * p.rows * 64, 0);
    }

    void readScan(size_t i, size_t to) {
        int count = at(in, i);
        if (parts.empty() || count < 1 || count > 4 || to - i != 4 + (size_t)count * 2) throw damaged();
        Scan s;
        for (int k = 0; k < count; k++) {
            Part* found = nullptr;
            for (Part& p : parts)
                if (p.id == in[i + 1 + k * 2] && std::find(s.parts.begin(), s.parts.end(), &p) == s.parts.end()) {
                    found = &p;
                    break;
                }
            int codes = in[i + 2 + k * 2];
            if (!found || codes >> 4 > 3 || (codes & 15) > 3) throw damaged();
            s.parts.push_back(found);
            s.firstTable.push_back(codes >> 4);
            s.otherTable.push_back(codes & 15);
        }
        i += 1 + count * 2;
        s.from = progressive ? in[i] : 0;
        s.to = progressive ? in[i + 1] : 63;
        s.high = progressive ? in[i + 2] >> 4 : 0;
        s.low = progressive ? in[i + 2] & 15 : 0;
        if (s.to > 63 || s.from > s.to || s.low > 13) throw damaged();
        if (progressive && (s.from ? count > 1 : s.to > 0)) throw damaged();

        next = to;
        have = blocksToSkip = 0;
        for (Part* p : s.parts) {
            p->previous = 0;
            if (!s.from) p->seen = true;
        }
        // One part on its own stores only its visible blocks. Several take turns, group by group.
        const bool alone = count == 1;
        const int wide = alone ? s.parts[0]->wide : groupsWide, high = alone ? s.parts[0]->high : groupsHigh;
        int untilRestart = restartEvery;
        for (int y = 0; y < high; y++)
            for (int x = 0; x < wide; x++) {
                if (restartEvery && !untilRestart--) {
                    restart(s);
                    untilRestart = restartEvery - 1;
                }
                for (size_t k = 0; k < s.parts.size(); k++) {
                    Part& p = *s.parts[k];
                    if (alone) {
                        readBlock(block(p, x, y), s, k);
                        continue;
                    }
                    for (int v = 0; v < p.down; v++)
                        for (int h = 0; h < p.across; h++) readBlock(block(p, x * p.across + h, y * p.down + v), s, k);
                }
            }
    }

    static int16_t* block(Part& p, int x, int y) { return &p.numbers[((size_t)y * p.rowLength + x) * 64]; }
    static const int16_t* block(const Part& p, int x, int y) { return &p.numbers[((size_t)y * p.rowLength + x) * 64]; }

    // Restart markers let a viewer pick up again after damage
    void restart(const Scan& s) {
        have = blocksToSkip = 0;
        while (at(in, next) == 0xFF && at(in, next + 1) == 0xFF) next++;
        if (at(in, next) != 0xFF || at(in, next + 1) < 0xD0 || at(in, next + 1) > 0xD7) throw damaged();
        next += 2;
        for (Part* p : s.parts) p->previous = 0;
    }

    void readBlock(int16_t* b, const Scan& s, size_t k) {
        if (!progressive) {
            readFirst(b, s, k);
            readOthers(b, 1, 63, 0, tables[1][s.otherTable[k]]);
        } else if (!s.from) {
            if (!s.high) readFirst(b, s, k);
            else if (bit()) b[0] = (int16_t)(b[0] | 1 << s.low);
        } else if (!s.high) {
            if (blocksToSkip) blocksToSkip--;
            else readOthers(b, s.from, s.to, s.low, tables[1][s.otherTable[k]]);
        } else refine(b, s, tables[1][s.otherTable[k]]);
    }

    void readFirst(int16_t* b, const Scan& s, size_t k) {
        int size = decode(tables[0][s.firstTable[k]]);
        if (size > 15) throw damaged();
        Part& p = *s.parts[k];
        p.previous = checked(p.previous + signedBits(size));
        b[0] = checked(p.previous * (1 << s.low));
    }

    // Each code holds how many zeros to skip, and the size of the number that follows them
    void readOthers(int16_t* b, int from, int to, int low, const Table& t) {
        for (int k = from; k <= to; k++) {
            int code = decode(t), zeros = code >> 4, size = code & 15;
            if (size) {
                k += zeros;
                if (k > to) throw damaged();
                b[k] = checked(signedBits(size) * (1 << low));
            } else if (zeros == 15) k += 15;
            else {                          // the rest of this block is zero, and maybe of the following ones too
                blocksToSkip = (1 << zeros) - 1 + bits(zeros);
                if (blocksToSkip && !progressive) throw damaged();
                return;
            }
        }
    }

    // Adds one more bit to numbers that are already known, and fills in new ones between them
    void refine(int16_t* b, const Scan& s, const Table& t) {
        const int one = 1 << s.low;
        int k = s.from;
        if (!blocksToSkip) {
            for (; k <= s.to; k++) {
                int code = decode(t), zeros = code >> 4, size = code & 15, value = 0;
                if (size > 1) throw damaged();
                if (size) value = bit() ? one : -one;
                else if (zeros < 15) {
                    blocksToSkip = (1 << zeros) + bits(zeros);
                    break;
                }
                for (; k <= s.to; k++) {
                    if (b[k]) refineOne(b[k], one);
                    else if (!zeros--) {
                        b[k] = (int16_t)value;
                        break;
                    }
                }
            }
        }
        if (blocksToSkip) {
            for (; k <= s.to; k++)
                if (b[k]) refineOne(b[k], one);
            blocksToSkip--;
        }
    }

    void refineOne(int16_t& v, int one) {
        if (bit() && !(v & one)) v = checked(v + (v > 0 ? one : -one));
    }

    // ---------- Writing ----------

    // Used twice. The first time only counts how often each code is needed, so the best codes can be chosen.
    struct Writer {
        Bytes out;
        std::vector<size_t> uses[2][2];
        std::vector<int> lengths[2][2];
        std::vector<unsigned> codes[2][2];
        bool counting;
        unsigned buffer;
        int have;

        Writer() : counting(true), buffer(0), have(0) {
            for (int kind = 0; kind < 2; kind++)
                for (int slot = 0; slot < 2; slot++) uses[kind][slot].assign(257, 0);
        }

        void bits(unsigned value, int count) {
            for (int k = count - 1; k >= 0; k--) {
                buffer = buffer << 1 | (value >> k & 1);
                if (++have < 8) continue;
                out.push_back((Byte)buffer);
                if ((buffer & 0xFF) == 0xFF) out.push_back(0);      // so it isn't mistaken for a marker
                have = 0;
            }
        }

        // Writes the code, then the number itself
        void put(int kind, int slot, int zeros, int number) {
            int size = 0;
            for (int left = std::abs(number); left; left >>= 1) size++;
            if (size > 15) throw damaged();
            int code = zeros << 4 | size;
            if (counting) uses[kind][slot][code]++;
            else {
                bits(codes[kind][slot][code], lengths[kind][slot][code]);
                bits(number < 0 ? number - 1 : number, size);
            }
        }

        void put16(int v) {
            out.push_back((Byte)(v >> 8));
            out.push_back((Byte)v);
        }

        void section(int kind, const Bytes& contents) {
            out.push_back(0xFF);
            out.push_back((Byte)kind);
            put16((int)contents.size() + 2);
            out.insert(out.end(), contents.begin(), contents.end());
        }
    };

    static void writeBlock(Writer& w, const int16_t* b, int slot, int& previous) {
        w.put(0, slot, 0, b[0] - previous);
        previous = b[0];
        int zeros = 0;
        for (int k = 1; k < 64; k++) {
            if (!b[k]) {
                zeros++;
                continue;
            }
            for (; zeros > 15; zeros -= 16) w.put(1, slot, 15, 0);
            w.put(1, slot, zeros, b[k]);
            zeros = 0;
        }
        if (zeros) w.put(1, slot, 0, 0);
    }

    void writeScans(Writer& w) const {
        int blocksPerGroup = 0;
        for (const Part& p : parts) blocksPerGroup += p.across * p.down;
        const bool together = parts.size() > 1 && blocksPerGroup <= 10;     // the most that the JPG standard allows
        for (size_t first = 0; first < parts.size(); first += together ? parts.size() : 1) {
            const size_t last = together ? parts.size() : first + 1;
            if (!w.counting) {
                Bytes about(1, (Byte)(last - first));
                for (size_t k = first; k < last; k++) {
                    about.push_back((Byte)(k + 1));         // parts are simply numbered from 1
                    about.push_back(k ? 0x11 : 0);
                }
                about.push_back(0);
                about.push_back(63);
                about.push_back(0);
                w.section(0xDA, about);
            }
            std::vector<int> previous(parts.size(), 0);
            const int wide = together ? groupsWide : parts[first].wide, high = together ? groupsHigh : parts[first].high;
            for (int y = 0; y < high; y++)
                for (int x = 0; x < wide; x++)
                    for (size_t k = first; k < last; k++) {
                        const Part& p = parts[k];
                        for (int v = 0; v < (together ? p.down : 1); v++)
                            for (int h = 0; h < (together ? p.across : 1); h++)
                                writeBlock(w, block(p, together ? x * p.across + h : x, together ? y * p.down + v : y), k ? 1 : 0, previous[k]);
                    }
            if (!w.counting && w.have) w.bits(0x7F, 8 - w.have);
        }
    }

    // Whether any block that uses this table has something at this place
    bool isNumberUsed(int slot, int place) const {
        for (const Part& p : parts)
            for (size_t i = place; p.scale == slot && i < p.numbers.size(); i += 64)
                if (p.numbers[i]) return true;
        return false;
    }

    // The last group can hold blocks outside the picture. Viewers never show those, so they are emptied.
    void emptyUnseenBlocks() {
        for (Part& p : parts)
            for (int y = 0; y < p.rows; y++)
                for (int x = 0; x < p.rowLength; x++) {
                    if (x < p.wide && y < p.high) continue;
                    int16_t* b = block(p, x, y);
                    std::fill(b, b + 64, (int16_t)0);
                    b[0] = x ? block(p, x - 1, y)[0] : block(p, x, y - 1)[0];
                }
    }
};

inline Bytes Jpeg::write(int turn) const {
    Writer w;
    writeScans(w);
    for (int kind = 0; kind < 2; kind++)
        for (int slot = 0; slot < 2; slot++) {
            // The JPG standard keeps the code made only of ones free. Value 256 is not real, and takes that code.
            w.uses[kind][slot][256] = 1;
            for (size_t& u : w.uses[kind][slot]) u *= 2;
            w.uses[kind][slot][256] = 1;
            w.lengths[kind][slot] = codeLengths(w.uses[kind][slot], 16);
            w.codes[kind][slot] = codesFor(w.lengths[kind][slot]);
        }
    w.counting = false;

    w.out.push_back(0xFF);
    w.out.push_back(0xD8);
    // Viewers need to know how the colours are stored. Without a note they go by the names of the parts.
    const bool namedRgb = parts.size() == 3 && parts[0].id == 'R' && parts[1].id == 'G' && parts[2].id == 'B';
    if (parts.size() < 4 && (jfif || adobe == 1 || (adobe < 0 && !namedRgb))) {
        w.section(0xE0, Bytes{'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1, 0, 1, 0, 0});
    } else if (adobe >= 0 || namedRgb) {
        w.section(0xEE, Bytes{'A', 'd', 'o', 'b', 'e', 0, 100, 0, 0, 0, 0, (Byte)std::max(adobe, 0)});
    }
    if (turn > 1)
        w.section(0xE1, Bytes{'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 0x01, 0x12, 0, 3, 0, 0, 0, 1,
                              0, (Byte)turn, 0, 0, 0, 0, 0, 0});

    bool wideNumbers = false;
    for (int slot = 0; slot < 4; slot++) {
        bool used = false;
        for (const Part& p : parts) used = used || p.scale == slot;
        if (!used) continue;
        std::vector<int> scale = scales[slot];
        if (scale.empty()) throw damaged();
        for (int k = 1; k < 64; k++)
            if (!isNumberUsed(slot, k)) scale[k] = scale[k - 1];        // or it could hold anything
        const bool wide = *std::max_element(scale.begin(), scale.end()) > 255;
        wideNumbers = wideNumbers || wide;
        Bytes table(1, (Byte)(wide << 4 | slot));
        for (int v : scale) {
            if (wide) table.push_back((Byte)(v >> 8));
            table.push_back((Byte)v);
        }
        w.section(0xDB, table);
    }

    Bytes layout = {8, (Byte)(height >> 8), (Byte)height, (Byte)(width >> 8), (Byte)width, (Byte)parts.size()};
    for (size_t k = 0; k < parts.size(); k++) {
        layout.push_back((Byte)(k + 1));
        layout.push_back((Byte)(parts[k].across << 4 | parts[k].down));
        layout.push_back((Byte)parts[k].scale);
    }
    w.section(wideNumbers ? 0xC1 : 0xC0, layout);

    for (int kind = 0; kind < 2; kind++)
        for (int slot = 0; slot < (parts.size() > 1 ? 2 : 1); slot++) {
            Bytes table(1, (Byte)(kind << 4 | slot)), values;
            for (int length = 1; length <= 16; length++) {
                size_t before = values.size();
                for (int v = 0; v < 256; v++)
                    if (w.lengths[kind][slot][v] == length) values.push_back((Byte)v);
                table.push_back((Byte)(values.size() - before));
            }
            table.insert(table.end(), values.begin(), values.end());
            w.section(0xC4, table);
        }

    writeScans(w);
    w.out.push_back(0xFF);
    w.out.push_back(0xD9);
    return w.out;
}

#endif
