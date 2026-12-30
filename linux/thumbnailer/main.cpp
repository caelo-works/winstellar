// nuxstellar-thumbnailer [-s SIZE] INPUT OUTPUT.png
//
// Called by file managers through the freedesktop .thumbnailer mechanism. It
// must assume nothing about its surroundings: GNOME runs it sandboxed, with no
// home directory, no network and a private /tmp.

#include "thumbnail.h"

#include <png.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr int kDefaultSize = 256;
constexpr int kMaxSize = 4096;

bool write_png(const char* path, const fitsx::RenderedBitmap& bmp) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    image.width = static_cast<png_uint_32>(bmp.width);
    image.height = static_cast<png_uint_32>(bmp.height);
    image.format = PNG_FORMAT_BGR;   // always opaque: drop the alpha byte

    std::vector<unsigned char> bgr(static_cast<size_t>(bmp.width) * bmp.height * 3);
    for (size_t i = 0, n = bgr.size() / 3; i < n; ++i)
        std::memcpy(&bgr[i * 3], &bmp.bgra[i * 4], 3);

    if (png_image_write_to_file(&image, path, 0, bgr.data(), 0, nullptr)) return true;
    std::fprintf(stderr, "nuxstellar-thumbnailer: %s: %s\n", path, image.message);
    return false;
}

int usage() {
    std::fputs("usage: nuxstellar-thumbnailer [-s SIZE] INPUT OUTPUT.png\n", stderr);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    int size = kDefaultSize;
    int arg = 1;
    if (argc > 2 && std::strcmp(argv[1], "-s") == 0) {
        char* end = nullptr;
        const long v = std::strtol(argv[2], &end, 10);
        if (*end != '\0' || v < 1 || v > kMaxSize) return usage();
        size = static_cast<int>(v);
        arg = 3;
    }
    if (argc - arg != 2) return usage();

    std::string error;
    const auto bmp = nuxstellar::render_thumbnail(argv[arg], size, &error);
    if (bmp.width <= 0 || bmp.height <= 0) {
        std::fprintf(stderr, "nuxstellar-thumbnailer: %s: %s\n", argv[arg], error.c_str());
        return 1;
    }
    return write_png(argv[arg + 1], bmp) ? 0 : 1;
}
