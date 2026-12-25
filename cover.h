// A picture that data can be hidden in.
#ifndef PHANTIXEL_COVER_H
#define PHANTIXEL_COVER_H

#include "cleaning.h"
#include <memory>

// To the vault, every picture is a long row of places that hold one bit each. A bit is stored by making a value odd or
// even, so it doesn't matter what the values are: colours in a PNG or BMP, wave strengths in a JPG.
class Cover {
public:
    virtual ~Cover() {}
    virtual size_t places() const = 0;
    virtual Bytes save() const = 0;             // the picture as a new file
    virtual std::string advice() const { return ""; }

    int bit(size_t place) const { return value(place) & 1; }

    // If the value is wrong, it is swapped with a neighbour. Stego Password Vault only ever swapped 6 with 7 and 8 with 9,
    // never 7 with 8. That habit leaves a pattern, which is what RS analysis looks for. So half of the places use the
    // other pairs: 5 with 6, and 7 with 8. As long as a place keeps its kind of pairs, saving again and again only
    // switches between the same two values.
    void setBit(size_t place, int bit, bool otherPairs) {
        const int v = value(place);
        if ((v & 1) == bit) return;
        const bool atTheEdge = v < lowest + 2 || v > highest - 2;       // there, the other pair would leave the range
        change(place, otherPairs && !atTheEdge ? ((v + 1) ^ 1) - 1 : v ^ 1);
    }

protected:
    Cover(int low, int high) : lowest(low), highest(high) {}
    virtual int value(size_t place) const = 0;
    virtual void change(size_t place, int v) = 0;

private:
    const int lowest, highest;                  // values never leave this range. The lowest is even and the highest odd.
};

// PNG and BMP: one place for each colour of each pixel. See-through pixels are left alone, because nobody would expect
// their colours to vary.
class PixelCover : public Cover {
public:
    typedef void (*Writer)(const Picture& p, const std::vector<Colour>& colours, Bytes& out);

    PixelCover(Picture& p, const std::vector<Colour>& colours, Writer w) : Cover(0, 255), write(w) {
        std::swap(picture, p);
        if (!colours.empty()) useFullColour(colours);
        shades = picture.channels < 3 ? 1 : 3;
        if (picture.channels == shades) return;
        const size_t pixels = picture.data.size() / picture.channels;
        for (size_t i = 0; i < pixels; i++)
            if (picture.data[(i + 1) * picture.channels - 1] == 255) solid.push_back((unsigned)i);
        if (solid.size() == pixels) std::vector<unsigned>().swap(solid);
        else if (solid.empty()) throw PictureError("every pixel is partly see-through, so a change would stand out. Use another picture");
    }

    size_t places() const { return (solid.empty() ? picture.data.size() / picture.channels : solid.size()) * shades; }

    Bytes save() const {
        Bytes out;
        write(picture, std::vector<Colour>(), out);
        return out;
    }

    std::string advice() const {
        // In a drawing or a screenshot, a changed pixel stands out from the equal ones around it
        size_t looked = 0, equal = 0;
        const size_t row = (size_t)picture.width * picture.channels, n = picture.channels;
        for (int y = 1; y < picture.height; y += 1 + picture.height / 500)
            for (size_t i = y * row + n; i + n <= (y + 1) * row; i += n * (1 + picture.width / 500), looked++)
                equal += std::equal(&picture.data[i], &picture.data[i] + n, &picture.data[i - n])
                         && std::equal(&picture.data[i], &picture.data[i] + n, &picture.data[i - row]);
        if (!looked || equal * 5 < looked) return "";       // nothing to compare in a picture that is one pixel wide
        return number(equal * 100 / looked) + "% of this picture is flat colour, where changes are easier to spot. A photo hides them better";
    }

private:
    Picture picture;
    Writer write;
    int shades;                     // how many of the channels are colours, and not transparency
    std::vector<unsigned> solid;    // the pixels that aren't see-through, or empty if that is all of them

    int value(size_t place) const { return picture.data[index(place)]; }
    void change(size_t place, int v) { picture.data[index(place)] = (Byte)v; }

    size_t index(size_t place) const {
        const size_t pixel = place / shades;
        return (solid.empty() ? pixel : solid[pixel]) * picture.channels + place % shades;
    }

    // Replaces colour numbers by the colours themselves
    void useFullColour(const std::vector<Colour>& colours) {
        bool seeThrough = false;
        for (const Colour& c : colours) seeThrough = seeThrough || c.solid < 255;
        Bytes full;
        full.reserve(picture.data.size() * (seeThrough ? 4 : 3));
        for (Byte n : picture.data) {
            const Colour c = n < colours.size() ? colours[n] : Colour{0, 0, 0, 255};
            for (Byte v : {c.red, c.green, c.blue}) full.push_back(v);
            if (seeThrough) full.push_back(c.solid);
        }
        picture.data.swap(full);
        picture.channels = seeThrough ? 4 : 3;
    }
};

#endif
