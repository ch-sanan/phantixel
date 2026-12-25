// Unpacks DEFLATE data (RFC 1951), the compression used inside PNG files.
// The decoding method follows Mark Adler's "puff", the simple reference decoder that ships with zlib.
#ifndef PHANTIXEL_INFLATE_H
#define PHANTIXEL_INFLATE_H

#include "bytes.h"

class Inflater {
public:
    enum Result { DONE, DAMAGED, TOO_LONG };

    Inflater(const Bytes& packed, size_t start) : in(packed), next(start), bitBuffer(0), bitCount(0), limit(0) {}

    // Stops at `most` bytes, so a tiny file can't unpack into something that fills the memory
    Result run(Bytes& out, size_t most) {
        limit = most;
        try {
            bool last = false;
            while (!last) {
                last = bits(1) == 1;
                int kind = bits(2);
                if (kind == 0) copyBlock(out);
                else if (kind == 1) fixedBlock(out);
                else if (kind == 2) dynamicBlock(out);
                else throw DAMAGED;
            }
            return DONE;
        } catch (Result why) {
            return why;
        }
    }

    // The first byte that was not needed
    size_t position() const { return next; }

private:
    // Huffman codes sorted by length, which is all that is needed to decode them
    struct Table {
        int count[16];      // how many codes have each length
        int symbol[288];
    };

    const Bytes& in;
    size_t next;
    unsigned bitBuffer;
    int bitCount;
    size_t limit;

    int bits(int need) {
        while (bitCount < need) {
            if (next >= in.size()) throw DAMAGED;
            bitBuffer |= (unsigned)in[next++] << bitCount;
            bitCount += 8;
        }
        int value = bitBuffer & ((1u << need) - 1);
        bitBuffer >>= need;
        bitCount -= need;
        return value;
    }

    void write(Bytes& out, Byte b) {
        if (out.size() >= limit) throw TOO_LONG;
        out.push_back(b);
    }

    static Table makeTable(const int* lengths, int n) {
        Table t = {};
        for (int i = 0; i < n; i++) t.count[lengths[i]]++;
        t.count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; len++) {
            left = left * 2 - t.count[len];
            if (left < 0) throw DAMAGED;    // more codes than fit
        }
        int start[16] = {0};
        for (int len = 1; len < 15; len++) start[len + 1] = start[len] + t.count[len];
        for (int i = 0; i < n; i++)
            if (lengths[i]) t.symbol[start[lengths[i]]++] = i;
        return t;
    }

    int decode(const Table& t) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= bits(1);
            if (code - t.count[len] < first) return t.symbol[index + code - first];
            index += t.count[len];
            first = (first + t.count[len]) * 2;
            code *= 2;
        }
        throw DAMAGED;
    }

    void copyBlock(Bytes& out) {
        bitBuffer = 0;      // copied blocks start on a whole byte
        bitCount = 0;
        unsigned length = le16(in, next), check = le16(in, next + 2);
        if (next + 4 > in.size() || (length ^ 0xFFFF) != check || length > in.size() - next - 4) throw DAMAGED;
        next += 4;
        while (length--) write(out, in[next++]);
    }

    void fixedBlock(Bytes& out) {
        int lengths[288], distances[30];
        for (int i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        for (int i = 0; i < 30; i++) distances[i] = 5;
        codedBlock(out, makeTable(lengths, 288), makeTable(distances, 30));
    }

    void dynamicBlock(Bytes& out) {
        static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        int literals = bits(5) + 257, distances = bits(5) + 1, codes = bits(4) + 4;
        if (literals > 286 || distances > 30) throw DAMAGED;
        int lengths[286 + 30] = {0};
        for (int i = 0; i < codes; i++) lengths[order[i]] = bits(3);
        Table lengthCodes = makeTable(lengths, 19);

        int n = 0;
        std::fill(lengths, lengths + 316, 0);
        while (n < literals + distances) {
            int symbol = decode(lengthCodes);
            if (symbol < 16) {
                lengths[n++] = symbol;
                continue;
            }
            if (symbol == 16 && n == 0) throw DAMAGED;
            int value = symbol == 16 ? lengths[n - 1] : 0;
            int times = symbol == 16 ? 3 + bits(2) : symbol == 17 ? 3 + bits(3) : 11 + bits(7);
            if (n + times > literals + distances) throw DAMAGED;
            while (times--) lengths[n++] = value;
        }
        codedBlock(out, makeTable(lengths, literals), makeTable(lengths + literals, distances));
    }

    void codedBlock(Bytes& out, const Table& literalCodes, const Table& distanceCodes) {
        static const int lengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27,
                                           31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const int lengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                            2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int distanceBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                             193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                             6145, 8193, 12289, 16385, 24577};
        static const int distanceExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6,
                                              6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (true) {
            int symbol = decode(literalCodes);
            if (symbol == 256) return;
            if (symbol < 256) {
                write(out, (Byte)symbol);
                continue;
            }
            symbol -= 257;
            if (symbol >= 29) throw DAMAGED;
            int length = lengthBase[symbol] + bits(lengthExtra[symbol]);
            symbol = decode(distanceCodes);
            if (symbol >= 30) throw DAMAGED;
            size_t distance = distanceBase[symbol] + bits(distanceExtra[symbol]);
            if (distance > out.size()) throw DAMAGED;
            while (length--) write(out, out[out.size() - distance]);
        }
    }
};

#endif
