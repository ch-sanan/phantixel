// Checks that Phantixel finds what it should, stays quiet about normal pictures, makes clean copies,
// and keeps the passwords in a vault safe.
// Every picture is built in memory, so this needs no other files.
//
// Build:  g++ -O2 -static tests.cpp -o tests.exe
// Run:    tests

#include "scanner.h"
#include "vault.h"
#include <iostream>
#include <random>

static int passed = 0, failed = 0;

static void check(bool ok, const std::string& what) {
    ok ? passed++ : failed++;
    if (!ok) std::cout << "FAILED: " << what << "\n";
}

// Scans the bytes as if they came from a file with this name, then checks the risk level and the reason given
static void expect(const std::string& what, const Bytes& d, const std::string& name, const std::string& level,
                   const std::string& reason = "") {
    Report r;
    scan(d, name, r);
    bool found = reason.empty();
    std::string all;
    for (const Finding& f : r.findings()) {
        found = found || f.text.find(reason) != std::string::npos;
        all += "\n    " + number(f.risk) + " " + f.text;
    }
    check(r.level() == level && found, what + ": expected " + level + " \"" + reason + "\" but got " + r.level() + all);
}

// ---------- Building pictures ----------

static std::mt19937 dice(1);

static Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }
static Bytes operator+(Bytes a, const Bytes& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
static Bytes big(unsigned v, int size) {
    Bytes b;
    while (size--) b.push_back((Byte)(v >> 8 * size));
    return b;
}
static Bytes little(unsigned v, int size) {
    Bytes b = big(v, size);
    std::reverse(b.begin(), b.end());
    return b;
}
static Bytes randomBytes(size_t n) {
    Bytes b;
    while (b.size() < n) b.push_back((Byte)dice());
    return b;
}

// Soft waves of colour with a little noise, like a photo
static Picture photo(int width, int height) {
    Picture p;
    p.width = width;
    p.height = height;
    p.channels = 3;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            for (int c = 0; c < 3; c++) {
                double noise = (int)(dice() % 5) + (int)(dice() % 5) + (int)(dice() % 5) - 6;
                p.data.push_back((Byte)(128 + 60 * std::sin(x / 41.0 + c) + 50 * std::cos(y / 29.0 - c) + noise));
            }
    return p;
}

static void setLowBit(Byte& b, int bit) { b = (Byte)((b & 0xFE) | bit); }

static Picture hideMessage(Picture p, const std::string& message, bool byColumn) {
    for (size_t i = 0; i < message.size() * 8; i++) {
        size_t pixel = i / 3, x = byColumn ? pixel / p.height : pixel % p.width, y = byColumn ? pixel % p.height : pixel / p.width;
        setLowBit(p.data[(y * p.width + x) * 3 + i % 3], message[i / 8] >> (7 - i % 8) & 1);
    }
    return p;
}

// Fills this share of the lowest bits, either all over the picture or from its first row on
static Picture hideRandom(Picture p, double share, bool scattered) {
    for (size_t i = 0; i < p.data.size(); i++)
        if (scattered ? dice() % 1000 < share * 1000 : i < p.data.size() * share) setLowBit(p.data[i], dice() & 1);
    return p;
}

// DEFLATE data that is only wrapped, not made smaller
static Bytes pack(const Bytes& raw) {
    Bytes out = {0x78, 0x01};
    for (size_t i = 0; i < raw.size(); i += 65535) {
        size_t n = std::min(raw.size() - i, (size_t)65535);
        out.push_back(i + n == raw.size());
        out = out + little((unsigned)n, 2) + little(~(unsigned)n, 2) + Bytes(raw.begin() + i, raw.begin() + i + n);
    }
    return out + Bytes(4);
}

static Bytes block(const std::string& type, const Bytes& contents) {
    Bytes body = text(type) + contents;
    unsigned crc = 0xFFFFFFFFu;
    for (Byte b : body) {
        crc ^= b;
        for (int k = 0; k < 8; k++) crc = crc & 1 ? crc >> 1 ^ 0xEDB88320u : crc >> 1;
    }
    return big((unsigned)contents.size(), 4) + body + big(~crc, 4);
}

static Bytes png(const Picture& p, const Bytes& extraBlocks = Bytes(), const Bytes& extraPixels = Bytes()) {
    Bytes raw;
    size_t row = p.width * 3;
    for (int y = 0; y < p.height; y++) {
        raw.push_back(0);
        raw.insert(raw.end(), p.data.begin() + y * row, p.data.begin() + (y + 1) * row);
    }
    return text("\x89PNG\r\n\x1A\n") + block("IHDR", big(p.width, 4) + big(p.height, 4) + Bytes{8, 2, 0, 0, 0}) + extraBlocks
           + block("IDAT", pack(raw) + extraPixels) + block("IEND", Bytes());
}

static Bytes bmp(const Picture& p) {
    size_t row = (p.width * 3 + 3) / 4 * 4;
    Bytes pixels(row * p.height);
    for (int y = 0; y < p.height; y++)
        for (int x = 0; x < p.width * 3; x++) pixels[(p.height - 1 - y) * row + x / 3 * 3 + 2 - x % 3] = p.data[(size_t)y * p.width * 3 + x];
    return text("BM") + little((unsigned)(54 + pixels.size()), 4) + Bytes(4) + little(54, 4) + little(40, 4) + little(p.width, 4)
           + little(p.height, 4) + Bytes{1, 0, 24, 0} + Bytes(24) + pixels;
}

static Bytes gif(const Bytes& beforeEnd = Bytes()) {
    return text("GIF89a") + Bytes{1, 0, 1, 0, 0x80, 0, 0, 255, 255, 255, 0, 0, 0, 0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 1, 0}
           + beforeEnd + Bytes{0x3B};
}

static Bytes section(int kind, const Bytes& contents) { return Bytes{0xFF, (Byte)kind} + big((unsigned)contents.size() + 2, 2) + contents; }

static Bytes jpg(const Bytes& beforePixels = Bytes(), const Bytes& afterPixels = Bytes()) {
    return Bytes{0xFF, 0xD8} + section(0xE0, text("JFIF") + Bytes(10)) + beforePixels + section(0xDB, Bytes(65))
           + section(0xDA, Bytes(10)) + Bytes{0x12, 0xFF, 0x00, 0x34, 0xFF, 0xD0, 0x56} + afterPixels + Bytes{0xFF, 0xD9};
}

static Bytes box(const std::string& name, const Bytes& contents) { return big((unsigned)contents.size() + 8, 4) + text(name) + contents; }

// The same picture of 20 by 18 pixels, saved in the two common ways
static const Bytes plainJpg = {
    255, 216, 255, 224, 0, 16, 74, 70, 73, 70, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 255, 219, 0, 67, 0, 13, 9, 10, 11, 10, 8,
    13, 11, 10, 11, 14, 14, 13, 15, 19, 32, 21, 19, 18, 18, 19, 39, 28, 30, 23, 32, 46, 41, 49, 48, 46, 41, 45, 44,
    51, 58, 74, 62, 51, 54, 70, 55, 44, 45, 64, 87, 65, 70, 76, 78, 82, 83, 82, 50, 62, 90, 97, 90, 80, 96, 74, 81,
    82, 79, 255, 219, 0, 67, 1, 14, 14, 14, 19, 17, 19, 38, 21, 21, 38, 79, 53, 45, 53, 79, 79, 79, 79, 79, 79, 79,
    79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79,
    79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 255, 192, 0, 17, 8, 0, 18, 0, 20, 3, 1, 34, 0, 2, 17,
    1, 3, 17, 1, 255, 196, 0, 24, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 6, 3, 5, 255, 196, 0, 32,
    16, 0, 1, 3, 4, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 4, 2, 33, 49, 97, 18, 34, 81, 161, 225, 255, 196, 0,
    22, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 5, 3, 255, 196, 0, 30, 17, 0, 1, 4, 1, 5, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 1, 2, 4, 49, 17, 19, 33, 81, 97, 240, 255, 218, 0, 12, 3, 1, 0, 2, 17, 3, 17, 0, 63, 0, 232,
    204, 141, 151, 53, 33, 60, 153, 166, 100, 217, 46, 92, 212, 157, 153, 62, 58, 98, 131, 195, 140, 104, 169, 144,
    156, 126, 131, 200, 166, 79, 92, 131, 13, 4, 224, 184, 145, 182, 50, 236, 42, 216, 181, 149, 95, 64, 21, 223, 94,
    232, 36, 50, 186, 112, 0, 4, 235, 46, 182, 143, 255, 217};
static const Bytes progressiveJpg = {
    255, 216, 255, 224, 0, 16, 74, 70, 73, 70, 0, 1, 1, 0, 0, 1, 0, 1, 0, 0, 255, 219, 0, 67, 0, 13, 9, 10, 11, 10, 8,
    13, 11, 10, 11, 14, 14, 13, 15, 19, 32, 21, 19, 18, 18, 19, 39, 28, 30, 23, 32, 46, 41, 49, 48, 46, 41, 45, 44,
    51, 58, 74, 62, 51, 54, 70, 55, 44, 45, 64, 87, 65, 70, 76, 78, 82, 83, 82, 50, 62, 90, 97, 90, 80, 96, 74, 81,
    82, 79, 255, 219, 0, 67, 1, 14, 14, 14, 19, 17, 19, 38, 21, 21, 38, 79, 53, 45, 53, 79, 79, 79, 79, 79, 79, 79,
    79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79,
    79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 79, 255, 194, 0, 17, 8, 0, 18, 0, 20, 3, 1, 34, 0, 2, 17,
    1, 3, 17, 1, 255, 196, 0, 24, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 5, 2, 4, 255, 196, 0, 22,
    1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 4, 2, 255, 218, 0, 12, 3, 1, 0, 2, 16, 3, 16, 0, 0, 1, 234,
    249, 151, 193, 232, 188, 140, 93, 151, 98, 177, 176, 27, 255, 0, 255, 196, 0, 24, 16, 0, 3, 1, 1, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 18, 16, 255, 218, 0, 8, 1, 1, 0, 1, 5, 2, 84, 42, 52, 42, 21, 26, 16, 185, 255, 196,
    0, 23, 17, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 1, 19, 255, 218, 0, 8, 1, 3, 1, 1, 63, 1, 140,
    220, 209, 99, 255, 196, 0, 23, 17, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 18, 255, 218, 0, 8, 1,
    2, 1, 1, 63, 1, 185, 184, 85, 127, 255, 196, 0, 20, 16, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 48, 255,
    218, 0, 8, 1, 1, 0, 6, 63, 2, 31, 255, 196, 0, 23, 16, 0, 3, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 16, 33,
    0, 255, 218, 0, 8, 1, 1, 0, 1, 63, 33, 80, 33, 192, 135, 141, 255, 218, 0, 12, 3, 1, 0, 2, 0, 3, 0, 0, 0, 16, 59,
    7, 192, 255, 196, 0, 24, 17, 0, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 16, 33, 49, 255, 218, 0, 8, 1,
    3, 1, 1, 63, 16, 21, 88, 96, 255, 196, 0, 26, 17, 0, 2, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 49, 1, 17,
    81, 97, 240, 255, 218, 0, 8, 1, 2, 1, 1, 63, 16, 138, 145, 92, 11, 218, 24, 255, 196, 0, 27, 16, 0, 2, 3, 0, 3, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 33, 81, 97, 49, 161, 241, 255, 218, 0, 8, 1, 1, 0, 1, 63, 16, 208, 85, 136,
    244, 66, 164, 220, 180, 59, 129, 159, 71, 3, 255, 217};

// A PNG that picks its colours from a list. `order` says where each colour is in the list, and `noise` changes low bits.
static Bytes numberedPng(const std::vector<int>& order, int noise) {
    Bytes list(256 * 3), raw;
    for (int i = 0; i < 64; i++)
        for (int c = 0; c < 3; c++) list[order[i] * 3 + c] = (Byte)((i * 4 + c * 60) % 256 / 2 * 2 + (noise ? dice() % 2 : 0));
    for (int y = 0; y < 30; y++) {
        raw.push_back(0);
        for (int x = 0; x < 40; x++) raw.push_back((Byte)order[(x * y + x) % 64]);
    }
    return text("\x89PNG\r\n\x1A\n") + block("IHDR", big(40, 4) + big(30, 4) + Bytes{8, 3, 0, 0, 0}) + block("PLTE", list)
           + block("IDAT", pack(raw)) + block("IEND", Bytes());
}

// The same picture as png() makes, but interlaced
static Bytes interlacedPng(const Picture& p) {
    static const int passes[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    Bytes raw;
    for (const int* s : passes)
        for (int y = s[1]; y < p.height && s[0] < p.width; y += s[3]) {
            raw.push_back(0);
            for (int x = s[0]; x < p.width; x += s[2])
                for (int c = 0; c < 3; c++) raw.push_back(p.data[(y * p.width + x) * 3 + c]);
        }
    return text("\x89PNG\r\n\x1A\n") + block("IHDR", big(p.width, 4) + big(p.height, 4) + Bytes{8, 2, 0, 0, 1}) + block("IDAT", pack(raw))
           + block("IEND", Bytes());
}

static bool contains(const Bytes& d, const Bytes& part) { return std::search(d.begin(), d.end(), part.begin(), part.end()) != d.end(); }

static Bytes cleanCopy(const Bytes& d) {
    Report after;
    return makeCleanCopy(d, after).file;
}

// The strongest check: when two files show the same picture but hide different data, nothing hidden can have come
// through if their clean copies are the same, byte for byte
static void expectSameCopy(const std::string& what, const Bytes& a, const Bytes& b) {
    const Bytes copy = cleanCopy(a);
    check(a != b && !copy.empty() && copy == cleanCopy(b), what);
}

static void testCleaning() {
    const Picture small1 = photo(60, 40);
    const Bytes secret = randomBytes(200), note = block("tEXt", text("note") + Bytes(1) + secret);
    const Picture other = hideRandom(small1, 1, false), another = hideRandom(small1, 1, false);

    expectSameCopy("cleaning a PNG", png(other, note, secret) + secret, png(another));
    expectSameCopy("cleaning a BMP", bmp(other) + secret, bmp(another));
    expectSameCopy("cleaning a GIF", gif(Bytes{0x21, 0xFE, 200} + secret + Bytes(1)) + secret, gif());
    expectSameCopy("cleaning an interlaced PNG", interlacedPng(other), png(another));
    std::vector<int> order;
    for (int i = 0; i < 256; i++) order.push_back(i);
    const Bytes sorted = numberedPng(order, 0);
    std::shuffle(order.begin(), order.end(), dice);
    expectSameCopy("cleaning a list of colours", numberedPng(order, 1), sorted);

    // The picture itself must stay the same, apart from the lowest bits
    Picture before, after;
    Report r;
    check(PngFormat().readPixels(cleanCopy(png(small1)), after, r) && after.width == 60 && after.height == 40, "a clean PNG can be read");
    int most = 0;
    for (size_t i = 0; i < after.data.size(); i++) most = std::max(most, std::abs(after.data[i] - small1.data[i]));
    check(after.data.size() == small1.data.size() && most == 1, "cleaning changes a colour by 1 at most");
    check(BmpFormat().readPixels(cleanCopy(bmp(small1)), before, r) && before.data == after.data, "PNG and BMP are cleaned alike");

    // JPG: both ways of saving hold the same picture, so reading them must give the same result
    check(Jpeg(plainJpg).write(1) == Jpeg(progressiveJpg).write(1), "both kinds of JPG are read alike");
    const Bytes camera = {'E', 'x', 'i', 'f', 0, 0, 'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1, 1, 0x12, 0, 3, 0, 0, 0, 1, 0, 6, 0, 0, 0, 0, 0, 0};
    const Bytes start = {0xFF, 0xD8}, rest(plainJpg.begin() + 2, plainJpg.end());
    const Bytes copy = cleanCopy(start + section(0xE1, camera + secret) + section(0xFE, secret) + rest + secret);
    check(!copy.empty() && !contains(copy, Bytes(secret.begin(), secret.begin() + 8)), "cleaning a JPG");
    check(contains(copy, Bytes(camera.begin(), camera.begin() + 26)), "a JPG taken sideways stays the right way up");
    expect("a clean JPG", copy, "a.jpg", "NONE FOUND");

    // No copy is better than a bad one
    const Bytes whole = png(small1);
    check(cleanCopy(Bytes(whole.begin(), whole.end() - 500)).empty(), "a PNG that is cut off is refused");
    check(cleanCopy(Bytes(plainJpg.begin(), plainJpg.end() - 60)).empty(), "a JPG that is cut off is refused");
    check(cleanCopy(jpg()).empty(), "a JPG without a real picture is refused");
    check(cleanCopy(text("hello")).empty(), "a text file is refused");
    for (const Bytes& d : {png(photo(9, 5)), interlacedPng(photo(9, 5)), sorted, bmp(photo(9, 5)), gif(), plainJpg, progressiveJpg})
        for (size_t n = 0; n < d.size(); n++) {
            cleanCopy(Bytes(d.begin(), d.begin() + n));     // must not crash wherever the file is cut off...
            Bytes damagedFile = d;
            damagedFile[n] ^= (Byte)(1 + dice() % 255);     // ...or whichever byte is wrong
            cleanCopy(damagedFile);
        }

    // The packers, checked by unpacking what they made
    const Bytes noise = randomBytes(70000);
    for (const Bytes& raw : {Bytes(1), Bytes(100000), noise, noise + noise, small1.data}) {
        Bytes packed, back;
        Deflater(packed).run(raw);
        check(Inflater(packed, 0).run(back, raw.size()) == Inflater::DONE && back == raw, "packing " + sizeText(raw.size()) + " for PNG");
    }
    for (int bits = 2; bits <= 8; bits++) {
        Bytes pixels, back;
        for (Byte b : small1.data + noise) pixels.push_back(b >> (8 - bits));
        check(unpackLzw(packLzw(pixels, bits), bits, pixels.size(), back) && back == pixels, "packing for GIF with " + number(bits) + " bits");
    }
    const std::vector<int> lengths = codeLengths({1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144, 233, 377}, 7);
    double space = 0;
    for (int length : lengths) space += std::pow(0.5, length);
    check(*std::max_element(lengths.begin(), lengths.end()) == 7 && space == 1, "codes stay within the length limit");
}

static Bytes fromHex(const std::string& s) {
    Bytes b;
    for (size_t i = 0; i < s.size(); i += 2) b.push_back((Byte)std::stoi(s.substr(i, 2), nullptr, 16));
    return b;
}

static void testVault() {
    // The encryption, against answers published for others to check with (RFC 7914 and the AES-GCM paper by McGrew and Viega)
    check(stretchPassword(std::string("Password"), text("NaCl"), 80000)
              == fromHex("4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"), "PBKDF2 gives the published answer");
    check(encrypt(Bytes(32), 0, Bytes(16)) == fromHex("cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919"),
          "AES-GCM gives the published answer");

    // These broke the older vaults: a "|", a zero, and letters that are equal to those of the key
    const std::string password = "violet tractor sunrise 71", hard = std::string("a|b\0c\"", 6) + password;
    const unsigned FEW = 10;            // rounds, to keep the tests quick
    Vault vault, found;
    vault.entries = {{"Gmail", "alice", hard, "note"}, {"Bank", "", "", ""}};
    const Picture photo1 = photo(300, 200);
    for (const Bytes& d : {png(photo1), bmp(photo1), interlacedPng(photo1)}) {
        const std::unique_ptr<ImageFormat> format(kindFromContents(d) == "PNG" ? (ImageFormat*)new PngFormat : new BmpFormat);
        const std::string kind = format->name();
        std::unique_ptr<Cover> cover = format->openCover(d);
        check(openVault(*cover, password, found, FEW) == NOT_OPENED, "a normal " + kind + " holds no vault");
        hideVault(*cover, vault, password, newSalt(), FEW);
        const Bytes made = cover->save();
        cover = format->openCover(made);
        check(openVault(*cover, password, found, FEW) == OPENED && found.pack() == vault.pack(), "a vault in a " + kind + " opens again");
        check(openVault(*cover, password + "2", found, FEW) == NOT_OPENED, "a wrong password doesn't open a " + kind);
        expect("a vault in a " + kind, made, "a." + kind, "NONE FOUND");
        check(openVault(*format->openCover(cleanCopy(made)), password, found, FEW) == NOT_OPENED, "cleaning removes a vault from a " + kind);

        Picture before, after;
        Report r;
        int most = 0;
        check(format->readPixels(d, before, r) && format->readPixels(made, after, r) && before.data.size() == after.data.size(), kind + " keeps its size");
        for (size_t i = 0; i < after.data.size(); i++) most = std::max(most, std::abs(after.data[i] - before.data[i]));
        check(most == 1, "a vault changes a colour of a " + kind + " by 1 at most");
    }

    // Change one hidden bit at a time. The path shows where they are.
    const std::unique_ptr<Cover> cover = PngFormat().openCover(png(photo1));
    hideVault(*cover, vault, password, newSalt(), FEW);
    HiddenPath path(cover->places(), publicKey());
    const MainKey main(password, findBytes(*cover, path, SALT_SIZE), FEW);
    path.followKey(main.forPlaces());
    int noticed = 0, tried = 0;
    for (size_t bits = (SAVE_SIZE + LENGTH_SIZE + STEP + SEAL_SIZE) * 8; bits--; tried++) {
        const size_t place = path.next();
        const int bit = cover->bit(place);
        cover->setBit(place, !bit, true);
        noticed += openVault(*cover, password, found, FEW) != OPENED;
        cover->setBit(place, bit, true);
    }
    check(noticed == tried && openVault(*cover, password, found, FEW) == OPENED, "every changed bit is noticed");

    // Saving many times may not leave more traces than saving once
    const std::unique_ptr<Cover> often = PngFormat().openCover(png(photo1));
    const Bytes salt = newSalt();
    std::set<Bytes> saves;
    for (int i = 0; i < 60; i++) {
        hideVault(*often, vault, password, i ? saltIn(*often) : salt, FEW);
        saves.insert(often->save());
    }
    Picture first, last;
    Report ignored;
    PngFormat().readPixels(png(photo1), first, ignored);
    PngFormat().readPixels(often->save(), last, ignored);
    int most = 0, changed = 0;
    for (size_t i = 0; i < last.data.size(); i++) {
        const int difference = std::abs(last.data[i] - first.data[i]);
        most = std::max(most, difference);
        changed += difference > 0;
    }
    check(most <= 2 && changed <= 324 * 8, "60 saves change no more than the places of one vault");
    check(saves.size() == 60 && saltIn(*often) == salt, "every save is encrypted differently, with the same salt");
    check(openVault(*often, password, found, FEW) == OPENED && found.pack() == vault.pack(), "a vault opens after 60 saves");

    // The first version had no save number. Its vaults must still open.
    const std::unique_ptr<Cover> early = PngFormat().openCover(png(photo1));
    HiddenPath earlyPath(early->places(), publicKey());
    const MainKey earlyMain(password, salt, FEW);
    const Bytes sealed = encrypt(earlyMain.forContents(Bytes()), 1, vault.pack());
    hideBytes(*early, earlyPath, salt);
    earlyPath.followKey(earlyMain.forPlaces());
    hideBytes(*early, earlyPath, encrypt(earlyMain.forContents(Bytes()), 0, Bytes{0, 0, 0, (Byte)sealed.size()}));
    hideBytes(*early, earlyPath, sealed);
    check(openVault(*early, password, found, FEW) == OPENED && found.pack() == vault.pack(), "a vault from the first version opens");

    // A path visits every place once
    HiddenPath all(1000, Bytes(KEY_SIZE, 7));
    std::set<size_t> visited;
    while (all.left()) visited.insert(all.next());
    check(visited.size() == 1000 && *visited.rbegin() == 999, "a path visits every place once");

    // Too much, too small, and not suitable
    Vault huge;
    huge.entries = {{"x", "", std::string(5000, 'x'), ""}};
    bool refused = false;
    try {
        hideVault(*cover, huge, password, newSalt(), FEW);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    check(refused && openVault(*cover, password, found, FEW) == OPENED, "too many passwords are refused, and the old ones stay");
    check(!roomIn(*PngFormat().openCover(png(photo(20, 20)))), "a tiny picture has no room");
    for (const Bytes& line : {png(photo(1, 90)), png(photo(90, 1))}) check(PngFormat().openCover(line)->advice().empty(), "a picture that is one line");
    Picture plain = photo(50, 50);
    std::fill(plain.data.begin(), plain.data.end(), (Byte)200);
    check(!PngFormat().openCover(png(plain))->advice().empty(), "flat colour gets a warning");
    try {
        GifFormat().openCover(gif());
        check(false, "a GIF is refused");
    } catch (const PictureError&) {
        check(true, "a GIF is refused");
    }
    for (size_t n = 0; n < vault.pack().size(); n++) {
        Bytes d = vault.pack();
        d[n] ^= 0x80;
        found.unpack(d);                // must not crash on a damaged list
        found.unpack(Bytes(d.begin(), d.begin() + n));
    }
}

// ---------- The tests ----------

int main() {
    const Picture small1 = photo(60, 40), large = photo(600, 400);
    const Bytes zip = text("PK\x03\x04") + Bytes{20, 0, 0, 0, 8, 0} + randomBytes(200);
    const Bytes script = text("$x = 1; PowerShell -EncodedCommand AAAA");
    Bytes program = text("MZ") + Bytes(126) + text("PE") + Bytes(100);
    program[0x3C] = 128;

    // Normal pictures
    expect("a normal PNG", png(large), "a.png", "NONE FOUND");
    expect("a normal BMP", bmp(large), "a.bmp", "NONE FOUND");
    expect("a normal GIF", gif(), "a.gif", "NONE FOUND");
    expect("a normal JPG", jpg(), "a.jpg", "NONE FOUND");
    expect("a JPG with a comment", jpg(section(0xFE, text("Taken at the beach"))), "a.jpg", "NONE FOUND");

    // Data after the end
    expect("a ZIP after a PNG", png(small1) + zip, "a.png", "HIGH", "ZIP");
    expect("a program after a JPG", jpg() + program, "a.jpg", "HIGH", "Windows program");
    expect("a ZIP after other bytes", jpg() + randomBytes(500) + zip, "a.jpg", "HIGH", "starting 500 bytes in");
    expect("a script after a GIF", gif() + script, "a.gif", "HIGH", "script");
    expect("encrypted data after a BMP", bmp(small1) + randomBytes(500), "a.bmp", "HIGH", "scrambled");
    expect("a note after a PNG", png(small1) + text("the key is under the mat"), "a.png", "MEDIUM", "under the mat");
    expect("padding after a BMP", bmp(small1) + Bytes(2), "a.bmp", "LOW", "padding");
    expect("an older picture's end", png(small1) + randomBytes(300) + block("IEND", Bytes()), "a.png", "MEDIUM", "older");

    // Data in the middle
    expect("a script in a JPG comment", jpg(section(0xFE, script)), "a.jpg", "HIGH", "script");
    expect("a ZIP in a camera section", jpg(section(0xE1, text("Exif") + Bytes(2) + zip)), "a.jpg", "HIGH", "ZIP");
    expect("a section after the image data", jpg(Bytes(), section(0xE5, text("hi"))), "a.jpg", "MEDIUM", "after the image data");
    expect("a script in PNG text", png(small1, block("tEXt", text("note") + Bytes(1) + script)), "a.png", "HIGH", "script");
    expect("a script in packed PNG text", png(small1, block("zTXt", text("note") + Bytes(2) + pack(script))), "a.png", "HIGH", "script");
    expect("an unknown PNG block", png(small1, block("abCd", Bytes(9))), "a.png", "LOW", "abCd");
    expect("data after the last PNG pixel", png(small1, Bytes(), zip), "a.png", "HIGH", "inside the image data");

    // Files made by the two vault projects
    const Bytes secret = randomBytes(70);
    expect("PixelCrypt PNG", png(small1) + big(70, 4) + text("vLsb") + secret, "a.png", "HIGH", "PixelCrypt");
    expect("PixelCrypt BMP", bmp(small1) + text("BMPS") + big(70, 4) + secret, "a.bmp", "HIGH", "PixelCrypt");
    expect("PixelCrypt GIF", gif(text("GIFS") + big(70, 4) + secret), "a.gif", "HIGH", "PixelCrypt");
    expect("PixelCrypt JPG", jpg(Bytes(), section(0xE1, text("STEGO:") + secret)), "a.jpg", "HIGH", "PixelCrypt");
    Bytes stego = bmp(small1);
    std::string words = "gmail alice Winter2026", key = "Zq9#";
    for (size_t i = 0; i < words.size(); i++) words[i] ^= key[i % key.size()];
    words += '\0';
    for (size_t i = 0; i < words.size() * 8; i++) setLowBit(stego[54 + i], words[i / 8] >> (7 - i % 8) & 1);
    expect("Stego Password Vault BMP", stego, "a.bmp", "HIGH", "Stego Password Vault");

    // Data in the lowest pixel bits
    const std::string message = "Meet me at the old bridge at noon";
    expect("a message by rows", png(hideMessage(large, message, false)), "a.png", "HIGH", "Meet me at the old bridge");
    expect("a message by columns", bmp(hideMessage(large, message, true)), "a.bmp", "HIGH", "Meet me at the old bridge");
    expect("30% scattered bits", png(hideRandom(large, 0.3, true)), "a.png", "MEDIUM", "RS analysis: about");
    expect("80% scattered bits", png(hideRandom(large, 0.8, true)), "a.png", "HIGH", "RS analysis: about");
    expect("the first 10% filled", png(hideRandom(large, 0.1, false)), "a.png", "HIGH", "the top rows");

    // What phones add
    const Bytes video = box("ftyp", text("mp42") + Bytes(8)) + box("mdat", randomBytes(400));
    expect("a second photo and a video", jpg() + jpg() + video, "a.jpg", "LOW", "short video");
    const Bytes longVideo = box("ftyp", text("mp42") + Bytes(8)) + big(1, 4) + text("mdat") + big(0, 4) + big(416, 4) + randomBytes(400);
    expect("a video with a long size", jpg() + longVideo, "a.jpg", "LOW", "short video");
    expect("a video that is cut off", jpg() + Bytes(video.begin(), video.begin() + 14), "a.jpg", "MEDIUM", "after the end");
    expect("a Samsung photo", jpg() + randomBytes(300) + text("SEFT"), "a.jpg", "LOW", "Samsung");
    expect("a ZIP that pretends to be Samsung data", jpg() + randomBytes(300) + zip + text("SEFT"), "a.jpg", "HIGH", "ZIP");
    expect("a ZIP inside the video", jpg() + video + box("free", zip), "a.jpg", "HIGH", "ZIP");

    // Names that lie
    expect("a PNG named .jpg", png(small1), "a.JPG", "LOW", "really a PNG");
    expect("a program named .png", program, "a.png", "HIGH", "Windows program");
    expect("a web page named .gif", text("<html>Not found</html>"), "a.gif", "MEDIUM", "isn't one");
    expect("an empty file", Bytes(), "a.bmp", "LOW", "empty");
    Report r;
    check(scan(text("RIFF....WEBPVP8 "), "a.jpg", r) == OTHER_PICTURE, "WebP is a picture that can't be checked");
    check(scan(text("hello"), "a.txt", r) == NOT_A_PICTURE, "a text file is not a picture");

    // Damaged and hostile files
    Bytes changed = png(small1);
    changed[45] ^= 1;
    expect("a changed PNG", changed, "a.png", "LOW", "checksum");
    expect("a PNG that claims to be gigantic",
           text("\x89PNG\r\n\x1A\n") + block("IHDR", big(~0u, 4) + big(~0u, 4) + Bytes{8, 6, 0, 0, 0}) + block("IEND", Bytes()), "a.png", "NONE FOUND");
    Bytes flood;
    for (int i = 0; i < 100000; i++) flood.insert(flood.end(), {0xFF, 0xE0, 0, 2, 'x'});
    Report many;
    scan(jpg(flood) + zip, "a.jpg", many);
    check(many.findings().size() <= 20 && many.score() == 90, "100,000 small findings don't push out the serious one");
    for (const Bytes& whole : {png(photo(9, 5)) + zip, bmp(photo(9, 5)) + zip, gif() + zip, jpg() + video + zip})
        for (size_t n = 0; n <= whole.size(); n++) {
            Report any;
            scan(Bytes(whole.begin(), whole.begin() + n), "a.png", any);    // must not crash wherever the file is cut off
        }

    // The unpacker, on data packed by zlib in its two real methods
    const Bytes fixedCodes = {
        120, 1, 203, 72, 205, 201, 201, 87, 200, 64, 144, 58, 10, 197, 37, 169, 233, 249, 0, 112, 8, 8, 235};
    const Bytes dynamicCodes = {
        120, 1, 5, 193, 65, 17, 0, 0, 12, 2, 160, 172, 204, 243, 97, 255, 2, 3, 55, 25, 145, 58, 90, 141, 155, 140, 72,
        29, 173, 198, 77, 70, 164, 142, 86, 227, 38, 35, 82, 71, 171, 113, 147, 17, 169, 163, 213, 184, 201, 136, 212,
        121, 248, 254, 46, 103};
    Bytes out;
    check(Inflater(fixedCodes, 2).run(out, 1000) == Inflater::DONE && out == text("hello hello hello, stego"), "unpacking with fixed codes");
    Bytes expected;
    for (int i = 0; i < 120; i++) expected.push_back((Byte)(97 + i * i % 7 * (i % 3)));
    out.clear();
    check(Inflater(dynamicCodes, 2).run(out, 1000) == Inflater::DONE && out == expected, "unpacking with dynamic codes");
    out.clear();
    check(Inflater(dynamicCodes, 2).run(out, 50) == Inflater::TOO_LONG && out.size() <= 50, "unpacking stops at the limit");

    testCleaning();
    testVault();

    std::cout << passed << " checks passed, " << failed << " failed\n";
    return failed ? 1 : 0;
}
