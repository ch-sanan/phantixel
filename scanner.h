// Runs every check on one file, or makes a clean copy of it.
#ifndef PHANTIXEL_SCANNER_H
#define PHANTIXEL_SCANNER_H

#include "formats.h"
#include <new>

enum Outcome { CHECKED, OTHER_PICTURE, NOT_A_PICTURE };

// The kind of picture the file's name claims to be, or "" if it doesn't claim to be one
inline std::string kindFromName(const std::string& path) {
    size_t dot = path.find_last_of("./\\");
    if (dot == std::string::npos || path[dot] != '.') return "";
    std::string ending = path.substr(dot + 1);
    for (char& c : ending)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    if (ending == "png") return "PNG";
    if (ending == "jpg" || ending == "jpeg" || ending == "jpe" || ending == "jfif") return "JPG";
    if (ending == "bmp" || ending == "dib") return "BMP";
    if (ending == "gif") return "GIF";
    return "";
}

// Needs only the first 32 bytes, so other files in a folder can be passed over quickly
inline bool mightBePicture(const Bytes& start, const std::string& path) {
    for (const auto& f : allFormats())
        if (f->matches(start)) return true;
    return !kindFromName(path).empty();
}

// Real pictures of a kind Phantixel can't check
inline bool isOtherPicture(const Bytes& d) {
    if (hasText(d, 0, "RIFF") && hasText(d, 8, "WEBP")) return true;
    if (hasText(d, 4, "ftyp"))
        for (const char* brand : {"heic", "heix", "hevc", "mif1", "msf1", "avif", "avis"})
            if (hasText(d, 8, brand)) return true;
    return hasText(d, 0, std::string("II*\0", 4)) || hasText(d, 0, std::string("MM\0*", 4))        // TIFF
        || hasText(d, 0, std::string("\0\0\1\0", 4)) || hasText(d, 0, std::string("\0\0\2\0", 4))   // Windows icon, cursor
        || hasText(d, 0, "8BPS");                                                                   // Photoshop
}

inline Outcome scan(const Bytes& d, const std::string& path, Report& r) {
    std::string claimed = kindFromName(path);
    for (const auto& format : allFormats()) {
        if (!format->matches(d)) continue;
        if (!claimed.empty() && claimed != format->name())
            r.add(10, "The name says " + claimed + ", but it is really a " + format->name());
        format->checkStructure(d, r);
        Picture p;
        if (!format->readPixels(d, p, r)) return CHECKED;
        if (lowBitsAreEmpty(p.data, 0, p.data.size())) {
            r.note("The lowest pixel bits hold no data. They only repeat the highest ones, as in a cleaned copy");
            return CHECKED;
        }
        findMessage(p, r);
        checkHiddenShare(p, r);
        return CHECKED;
    }
    if (claimed.empty()) return NOT_A_PICTURE;
    if (isOtherPicture(d)) return OTHER_PICTURE;
    if (d.empty()) r.add(10, "The file is empty");
    else {
        Guess g = identify(d, 0, d.size());
        r.add(std::max(g.risk, 40), "It is named like a picture but isn't one. It holds " + g.what);
    }
    return CHECKED;
}

// The real kind of picture, whatever the name says, or "" if Phantixel doesn't know it
inline std::string kindFromContents(const Bytes& d) {
    for (const auto& format : allFormats())
        if (format->matches(d)) return format->name();
    return "";
}

// `after` receives the scan of the new copy
inline CleanResult makeCleanCopy(const Bytes& d, Report& after) {
    CleanResult result;
    result.problem = "it is not a PNG, JPG, BMP or GIF picture";
    for (const auto& format : allFormats()) {
        if (!format->matches(d)) continue;
        result = format->clean(d);
        if (!result.problem.empty()) break;
        // A copy only counts as clean if it passes Phantixel's own scan
        scan(result.file, "", after);
        if (after.score()) {
            result = CleanResult();
            result.problem = "the new copy did not pass the scan (" + after.findings()[0].text + ")";
        }
        break;
    }
    return result;
}

#endif
