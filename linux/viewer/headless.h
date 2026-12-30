#pragma once

#include <QStringList>

namespace nux {

// Command lines that open no window and need no display:
//   nuxstellar --check <file>
//   nuxstellar --export <jpg|png|tif|fits> <in> <out>
//              [--rot 0|90|180|270] [--stretch auto|none] [--quality 1..100]
//
// The same options as WinStellar's. Returns the exit code, or -1 when the
// arguments ask for the normal window.
[[nodiscard]] int run_headless(const QStringList& args);

}  // namespace nux
