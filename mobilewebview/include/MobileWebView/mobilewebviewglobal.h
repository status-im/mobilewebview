#pragma once

#include <QtCore/qglobal.h>

// The CMake target defines MOBILEWEBVIEW_STATIC for a static build, both for
// the library and for whatever links it.
#if defined(MOBILEWEBVIEW_STATIC)
#  define MOBILEWEBVIEW_EXPORT
#elif defined(MOBILEWEBVIEW_LIBRARY)
#  define MOBILEWEBVIEW_EXPORT Q_DECL_EXPORT
#else
#  define MOBILEWEBVIEW_EXPORT Q_DECL_IMPORT
#endif
