// Reads frames on behalf of a file manager, which loads our extension into its
// own process: a damaged file may bring this program down, but not the file
// manager and the copies it has under way.
//
//   nuxstellar-columns             answer with the columns of each file
//   nuxstellar-columns --measure   measure each file first
//
// Requests: paths on standard input, each ended by a NUL byte.
// Answers:  one line each, in order; the fields of frame_fields.inc separated
//           by tabs. An empty line for a file that is not an image we can read.

#include "frame_info.h"

#include <sys/resource.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

namespace {

std::string answer(const char* path, bool measure) {
    if (measure) (void)nux::measure_frame(path);
    const nux::FrameInfo info = nux::read_frame_info(path);
    std::string line;
    if (!info.readable) return line;
    for (size_t i = 0; i < nux::kFieldCount; ++i) {
        if (i > 0) line += '\t';
        line += nux::sortable_text(static_cast<nux::Field>(i), info.fields[i]);
    }
    return line;
}

}  // namespace

int main(int argc, char** argv) {
    const bool measure = argc == 2 && std::strcmp(argv[1], "--measure") == 0;
    if (argc > 1 && !measure) {
        std::fputs("usage: nuxstellar-columns [--measure]\n", stderr);
        return 2;
    }
    if (measure) (void)::setpriority(PRIO_PROCESS, 0, 10);   // the desktop comes first

    char* path = nullptr;
    size_t capacity = 0;
    while (::getdelim(&path, &capacity, '\0', stdin) > 0) {
        std::string line;
        try {
            line = answer(path, measure);
        } catch (const std::exception&) {
            line.clear();   // out of memory on a corrupt header, for instance
        }
        line += '\n';
        if (std::fwrite(line.data(), 1, line.size(), stdout) != line.size() || std::fflush(stdout) != 0) break;
    }
    std::free(path);
    return 0;
}
