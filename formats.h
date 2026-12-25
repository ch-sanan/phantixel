// The kinds of picture that Phantixel knows. To add one, write a class that follows ImageFormat and list it here.
#ifndef PHANTIXEL_FORMATS_H
#define PHANTIXEL_FORMATS_H

#include "bmp.h"
#include "gif.h"
#include "jpg.h"
#include "png.h"
#include <memory>

inline const std::vector<std::unique_ptr<ImageFormat>>& allFormats() {
    static std::vector<std::unique_ptr<ImageFormat>> list;
    if (list.empty()) {
        list.emplace_back(new PngFormat);
        list.emplace_back(new JpgFormat);
        list.emplace_back(new BmpFormat);
        list.emplace_back(new GifFormat);
    }
    return list;
}

#endif
