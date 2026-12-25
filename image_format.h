// What every kind of picture must be able to do. PNG, JPG, BMP and GIF each follow this in a file of their own.
#ifndef PHANTIXEL_IMAGE_FORMAT_H
#define PHANTIXEL_IMAGE_FORMAT_H

#include "cleaning.h"
#include "cover.h"
#include "identify.h"
#include "lowbits.h"
#include "report.h"
#include <cstdint>

class ImageFormat {
public:
    virtual ~ImageFormat() {}
    virtual std::string name() const = 0;

    // Decides from the contents, because a file's name can lie
    virtual bool matches(const Bytes& d) const = 0;

    // Looks for bytes that a normal picture of this kind would not have
    virtual void checkStructure(const Bytes& d, Report& r) const = 0;

    // Unpacks the pixels for the lowest-bit tests. Returns false, and says why in the report, if that can't be done.
    virtual bool readPixels(const Bytes& d, Picture& p, Report& r) const = 0;

    // Makes a safe copy. The original file is never copied and edited. A new file is built from the picture alone, so
    // anything that isn't needed to show the picture is left behind, whether or not Phantixel knows what it is.
    CleanResult clean(const Bytes& d) const {
        CleanResult r;
        try {
            rebuild(d, r);
        } catch (const PictureError& e) {
            r = CleanResult();
            r.problem = e.what();
        }
        return r;
    }

    // Opens the picture so that a vault can be hidden in it, or throws PictureError
    virtual std::unique_ptr<Cover> openCover(const Bytes& d) const = 0;

protected:
    // Fills in the result, or throws PictureError
    virtual void rebuild(const Bytes& d, CleanResult& r) const = 0;

    // Big enough for a 100-megapixel photo, small enough not to run out of memory
    static const uint64_t MOST_PIXEL_BYTES = 300000000;

    // Reports the bytes from `from` up to `to`, which should not be there
    static void reportExtra(const Bytes& d, size_t from, size_t to, const std::string& where, Report& r) {
        if (from >= to) return;
        Guess g = identify(d, from, to);
        r.add(g.risk, sizeText(to - from) + " " + where + " (from byte " + number(from) + "): " + g.what);
    }

    static void noteClearedBits(CleanResult& r) { r.change("The lowest bit of every colour was cleared"); }

    static void reportCutShort(Report& r) {
        r.add(20, "The file stops before its end marker, so it is damaged or incomplete");
    }
};

#endif
