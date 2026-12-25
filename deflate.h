// Packs bytes with DEFLATE (RFC 1951), the compression used inside PNG files. The opposite of inflate.h.
#ifndef PHANTIXEL_DEFLATE_H
#define PHANTIXEL_DEFLATE_H

#include "bytes.h"
#include "huffman.h"

class Deflater {
public:
    explicit Deflater(Bytes& packed) : out(packed), bitBuffer(0), bitCount(0) {}

    void run(const Bytes& raw) {
        // Text that was seen before is written as "go back this far, copy this many". To find such places quickly, every
        // position is filed under a number made from its first three bytes.
        std::vector<int> newest(WINDOW, -1), older(WINDOW, -1);
        std::vector<Step> steps;
        size_t i = 0;
        while (i < raw.size()) {
            Step best = longestMatch(raw, i, newest, older);
            remember(raw, i, newest, older);
            // Waiting one byte sometimes gives a longer match
            bool wait = best.length && best.length < 32 && longestMatch(raw, i + 1, newest, older).length > best.length;
            if (!best.length || wait) {
                steps.push_back(Step{0, raw[i++]});
            } else {
                steps.push_back(best);
                for (int k = 1; k < best.length; k++) remember(raw, i + k, newest, older);
                i += best.length;
            }
            if (steps.size() == 60000 || i == raw.size()) {
                writeBlock(steps, i == raw.size());
                steps.clear();
            }
        }
        if (bitCount) out.push_back((Byte)bitBuffer);
    }

private:
    static const int WINDOW = 32768;        // DEFLATE can't look back further than this

    struct Step {
        int length;     // how many bytes to copy, or 0 for a single byte
        int value;      // how far back to copy from, or that single byte
    };

    Bytes& out;
    unsigned bitBuffer;
    int bitCount;

    static int fileUnder(const Bytes& d, size_t i) { return (d[i] << 10 ^ d[i + 1] << 5 ^ d[i + 2]) & (WINDOW - 1); }

    static void remember(const Bytes& d, size_t i, std::vector<int>& newest, std::vector<int>& older) {
        if (i + 3 > d.size()) return;
        int& first = newest[fileUnder(d, i)];
        older[i % WINDOW] = first;
        first = (int)i;
    }

    static Step longestMatch(const Bytes& d, size_t i, const std::vector<int>& newest, const std::vector<int>& older) {
        Step best = {0, 0};
        if (i + 3 > d.size()) return best;
        const int most = (int)std::min(d.size() - i, (size_t)258);
        int from = newest[fileUnder(d, i)];
        for (int tries = 0; tries < 32 && from >= 0 && (int)i - from < WINDOW; tries++) {
            int n = 0;
            if (!best.length || d[from + best.length] == d[i + best.length])
                while (n < most && d[from + n] == d[i + n]) n++;
            if (n >= 3 && n > best.length) best = Step{n, (int)i - from};
            if (best.length == most) break;
            int next = older[from % WINDOW];
            if (next >= from) break;        // that slot has been reused for a newer position
            from = next;
        }
        return best;
    }

    void bits(unsigned value, int count) {
        bitBuffer |= value << bitCount;
        for (bitCount += count; bitCount >= 8; bitCount -= 8, bitBuffer >>= 8) out.push_back((Byte)bitBuffer);
    }

    struct Codes {
        std::vector<int> lengths;
        std::vector<unsigned> codes;

        Codes(const std::vector<size_t>& uses, int longest) : lengths(codeLengths(uses, longest)), codes(codesFor(lengths)) {
            for (size_t i = 0; i < codes.size(); i++) {         // DEFLATE stores codes back to front
                unsigned turned = 0;
                for (int k = 0; k < lengths[i]; k++) turned = turned << 1 | (codes[i] >> k & 1);
                codes[i] = turned;
            }
        }
    };

    void code(const Codes& c, int value) { bits(c.codes[value], c.lengths[value]); }

    // Lengths and distances are sorted into groups. The code gives the group, and extra bits give the place inside it.
    struct Group {
        int number, extraBits, extra;
    };

    static Group lengthGroup(int length) {
        if (length == 258) return Group{285, 0, 0};
        int base = 3, g = 0, extraBits = 0;
        for (;; g++) {
            extraBits = g < 8 ? 0 : g / 4 - 1;
            if (length < base + (1 << extraBits)) break;
            base += 1 << extraBits;
        }
        return Group{257 + g, extraBits, length - base};
    }

    static Group distanceGroup(int distance) {
        int base = 1, g = 0, extraBits = 0;
        for (;; g++) {
            extraBits = g < 4 ? 0 : g / 2 - 1;
            if (distance < base + (1 << extraBits)) break;
            base += 1 << extraBits;
        }
        return Group{g, extraBits, distance - base};
    }

    void writeBlock(const std::vector<Step>& steps, bool last) {
        std::vector<size_t> valueUses(286, 0), distanceUses(30, 0);
        valueUses[256] = 1;                 // marks the end of the block
        for (const Step& s : steps) {
            valueUses[s.length ? lengthGroup(s.length).number : s.value]++;
            if (s.length) distanceUses[distanceGroup(s.value).number]++;
        }
        const Codes values(valueUses, 15), distances(distanceUses, 15);

        bits(last, 1);
        bits(2, 2);                         // this block brings its own codes
        writeCodes(values, distances);
        for (const Step& s : steps) {
            if (!s.length) {
                code(values, s.value);
                continue;
            }
            Group length = lengthGroup(s.length), distance = distanceGroup(s.value);
            code(values, length.number);
            bits(length.extra, length.extraBits);
            code(distances, distance.number);
            bits(distance.extra, distance.extraBits);
        }
        code(values, 256);
    }

    // The code lengths are packed too: 16 repeats the last one 3 to 6 times, 17 and 18 stand for a run of zeros
    void writeCodes(const Codes& values, const Codes& distances) {
        static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        std::vector<int> all = values.lengths;
        all.insert(all.end(), distances.lengths.begin(), distances.lengths.end());

        std::vector<Group> list;
        std::vector<size_t> uses(19, 0);
        for (size_t i = 0; i < all.size();) {
            int run = 1;
            while (i + run < all.size() && all[i + run] == all[i] && run < 138) run++;
            Group g = {all[i], 0, 0};
            if (all[i] == 0 && run >= 11) g = Group{18, 7, run - 11};
            else if (all[i] == 0 && run >= 3) g = Group{17, 3, run - 3};
            else if (i && all[i] == all[i - 1] && run >= 3) g = Group{16, 2, (run = std::min(run, 6)) - 3};
            else run = 1;
            list.push_back(g);
            uses[g.number]++;
            i += run;
        }

        const Codes lengthCodes(uses, 7);
        bits(286 - 257, 5);
        bits(30 - 1, 5);
        bits(19 - 4, 4);
        for (int o : order) bits(lengthCodes.lengths[o], 3);
        for (const Group& g : list) {
            code(lengthCodes, g.number);
            bits(g.extra, g.extraBits);
        }
    }
};

#endif
