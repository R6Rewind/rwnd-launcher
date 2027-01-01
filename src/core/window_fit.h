#pragma once
#include <algorithm>

namespace window_fit {

struct Area {
    int left, top, right, bottom;
    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
};
struct Size {
    int width, height;
};
struct Place {
    int x, y, width, height;
};

inline Size Smallest(const Area& work, Size wanted) {
    if (work.Width() <= 0 || work.Height() <= 0) return wanted;
    return {std::min(wanted.width, work.Width()), std::min(wanted.height, work.Height())};
}

inline Place Centre(const Area& work, Size wanted) {
    Size size = Smallest(work, wanted);
    return {work.left + (work.Width() - size.width) / 2, work.top + (work.Height() - size.height) / 2, size.width,
            size.height};
}

}
