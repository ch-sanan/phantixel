// JPG files: a list of sections that each start with the byte FF.
#ifndef PHANTIXEL_JPG_H
#define PHANTIXEL_JPG_H

#include "image_format.h"
#include "jpeg.h"
#include <ctime>

class JpgFormat : public ImageFormat {
public:
    std::string name() const { return "JPG"; }
    bool matches(const Bytes& d) const { return hasText(d, 0, "\xFF\xD8\xFF"); }

    void checkStructure(const Bytes& d, Report& r) const {
        size_t end = readPicture(d, 0, r);
        if (!end) {
            reportCutShort(r);
            return;
        }
        // Phones store extra pictures and short videos after the main photo. Step over those, then look at what is left.
        while (end < d.size()) {
            size_t next = end, after = 0;
            while (next < d.size() && d[next] == 0 && !hasText(d, next + 4, "ftyp")) next++;     // padding
            if (hasText(d, next, "\xFF\xD8\xFF")) {
                after = readPicture(d, next, r);
                if (after) r.add(5, "A second picture follows the main one (from byte " + number(next) + "), which phones often add");
            } else if (hasText(d, next + 4, "ftyp")) {
                after = skipVideo(d, next);
                if (after == next) break;       // the video is damaged or cut off
                Guess g = knownFileInside(d, next, after);
                if (g.risk) r.add(g.risk, "The video after the picture holds " + g.what);
                r.add(5, "A short video follows the picture (from byte " + number(next) + "), as in a phone's motion photo");
            }
            if (!after) break;
            end = after;
        }
        reportExtra(d, end, d.size(), "after the end of the picture", r);
    }

    bool readPixels(const Bytes&, Picture&, Report& r) const {
        r.notChecked("Data hidden in the image itself: JPG doesn't store exact pixels, and Phantixel can't test its compressed form yet");
        return false;
    }

    std::unique_ptr<Cover> openCover(const Bytes& d) const { return std::unique_ptr<Cover>(new JpgCover(d)); }

protected:
    void rebuild(const Bytes& d, CleanResult& r) const {
        Jpeg picture(d);
        const int turn = leaveOutSections(d, picture.endOfPicture(), r);
        leaveOutExtra(picture.endOfPicture(), d.size(), "after the end of the picture", r);

        std::mt19937 dice((unsigned)std::time(0) ^ (unsigned)std::clock() << 16 ^ (unsigned)d.size());      // different every time
        picture.clearHiddenBits(dice);
        r.change("The lowest bits of the compressed image were mixed up");
        r.file = picture.write(turn);
    }

private:
    // One place for each number that is at least 2, or at most -2. Changing 0 or 1 would show, and the change never
    // turns a 2 into a 1, so the same places are found again later.
    class JpgCover : public Cover {
    public:
        explicit JpgCover(const Bytes& d) : Cover(2, 1023), file(d), picture(file) {
            CleanResult ignored;
            turn = leaveOutSections(file, picture.endOfPicture(), ignored);
            numbers = picture.numbersFromTwo();
        }
        size_t places() const { return numbers.size(); }
        Bytes save() const { return picture.write(turn); }

    private:
        const Bytes file;
        Jpeg picture;
        int turn;
        std::vector<int16_t*> numbers;

        int value(size_t place) const { return std::abs(*numbers[place]); }
        void change(size_t place, int v) { *numbers[place] = (int16_t)(*numbers[place] < 0 ? -v : v); }
    };

    // Notes what surrounds the picture, and returns how it must be turned to be upright
    static int leaveOutSections(const Bytes& d, size_t end, CleanResult& r) {
        int turn = 1;
        for (size_t i = 2; i + 4 <= end;) {
            const int kind = d[i + 1];
            if (d[i] != 0xFF || kind == 0xFF || kind <= 0x01 || (kind >= 0xD0 && kind <= 0xD9)) {
                i++;
                continue;
            }
            const size_t from = i + 4, to = std::min(i + 2 + std::max(be16(d, i + 2), 2u), (unsigned)d.size());
            if (kind == 0xFE) r.leaveOut("comments");
            else if (kind == 0xE1 && hasText(d, from, "Exif")) {
                bool place = false;
                turn = readCameraNotes(d, from + 6, to, place);
                r.leaveOut(place ? "camera information, including where the picture was taken" : "camera information");
            } else if (kind == 0xE2 && hasText(d, from, "ICC_PROFILE")) noteColourProfile(d, from, to, r);
            else if (kind >= 0xE1 && kind <= 0xEF && !hasText(d, from, "Adobe")) r.leaveOut("other information sections");
            i = to;
            if (kind == 0xDA) i = nextMarker(d, i);
        }
        return turn;
    }

    // Camera notes are a list of numbered entries. Only how the camera was held matters for showing the picture.
    static int readCameraNotes(const Bytes& d, size_t start, size_t to, bool& place) {
        const Bytes notes(d.begin() + std::min(start, to), d.begin() + to);
        const bool little = hasText(notes, 0, "II");         // which end of a number comes first
        const size_t list = little ? le32(notes, 4) : be32(notes, 4);
        if (list > notes.size()) return 1;
        const unsigned count = little ? le16(notes, list) : be16(notes, list);
        int turn = 1;
        for (unsigned k = 0; k < count; k++) {
            const size_t entry = list + 2 + k * 12;
            const unsigned tag = little ? le16(notes, entry) : be16(notes, entry);
            if (tag == 0x0112) turn = little ? le16(notes, entry + 8) : be16(notes, entry + 8);
            if (tag == 0x8825) place = true;
        }
        return turn >= 1 && turn <= 8 ? turn : 1;
    }

    // Checks one picture that begins at `start`. Returns the position after its end marker, or 0 if there isn't one.
    static size_t readPicture(const Bytes& d, size_t start, Report& r) {
        size_t i = start + 2;
        bool pixelsSeen = false;
        while (i + 1 < d.size()) {
            if (d[i] != 0xFF) {
                size_t from = i;
                i = nextMarker(d, i);
                reportExtra(d, from, i, "between two sections of the file", r);
                continue;
            }
            int kind = d[i + 1];
            if (kind == 0xD9) return i + 2;
            if (kind == 0xFF) {
                i++;
                continue;
            }
            if (kind <= 0x01 || (kind >= 0xD0 && kind <= 0xD7)) {       // these have no contents
                i += 2;
                continue;
            }
            size_t length = be16(d, i + 2), body = i + 4, end = i + 2 + length;
            if (length < 2 || end > d.size()) return 0;
            if (kind == 0xFE || (kind >= 0xE0 && kind <= 0xEF)) checkSection(d, kind, body, end, pixelsSeen, r);
            i = end;
            if (kind == 0xDA) {
                pixelsSeen = true;
                i = nextMarker(d, i);
            }
        }
        return 0;
    }

    // Moves past image data to the next section. FF 00 and FF D0 to FF D7 belong to the image data.
    static size_t nextMarker(const Bytes& d, size_t i) {
        for (; i + 1 < d.size(); i++)
            if (d[i] == 0xFF && d[i + 1] != 0 && d[i + 1] != 0xFF && !(d[i + 1] >= 0xD0 && d[i + 1] <= 0xD7)) return i;
        return d.size();
    }

    static void checkSection(const Bytes& d, int kind, size_t from, size_t to, bool pixelsSeen, Report& r) {
        // The standard ones, and those written by well-known programs
        static const char* usual[] = {"JFIF", "JFXX", "Exif", "http://ns.adobe.com/", "ICC_PROFILE", "MPF", "Photoshop",
                                      "Adobe", "Ducky", "JP", "urn:iso:std:iso:ts:21496"};
        bool comment = kind == 0xFE, isUsual = false;
        for (const char* u : usual) isUsual = isUsual || hasText(d, from, u);
        Guess g = identifyMetadata(d, from, to, isUsual ? 80 : 75);     // the usual ones may hold small pictures and Base64
        std::string label = std::string(comment ? "comment" : "information section") + " at byte " + number(from);
        if (pixelsSeen)
            r.add(std::max(g.risk, 60), "The " + label + " comes after the image data, where cameras and editors don't put one"
                                            + (g.what.empty() ? "" : ". It holds " + g.what));
        else if (g.risk) r.add(g.risk, "The " + label + " holds " + g.what);
        else if (!comment && !isUsual && from < to) r.add(10, "The unusual " + label + " holds " + sizeText(to - from) + " that viewers ignore");
    }

    // A video is a list of boxes that each start with their own size and a four-letter name
    static size_t skipVideo(const Bytes& d, size_t i) {
        while (i + 8 <= d.size()) {
            size_t size = be32(d, i);
            if (size == 1 && !be32(d, i + 8)) size = be32(d, i + 12);      // long videos keep a bigger number after the name
            bool named = true;
            for (size_t k = i + 4; k < i + 8; k++) named = named && d[k] >= 32 && d[k] < 127;
            if (!named || size < 8 || size > d.size() - i) break;
            i += size;
        }
        return i;
    }
};

#endif
