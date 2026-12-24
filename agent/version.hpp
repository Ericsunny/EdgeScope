#pragma once

// Single product-version source. The Makefile injects the contents of the
// top-level VERSION file as EDGESCOPE_VERSION; the fallback keeps ad-hoc
// single-file builds working and is obviously not a release build.
#ifndef EDGESCOPE_VERSION
#define EDGESCOPE_VERSION "0.0.0-dev"
#endif

namespace edge {
inline constexpr const char* version = EDGESCOPE_VERSION;
} // namespace edge
