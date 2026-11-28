#include "util/buildinfo.h"

#if defined(__has_include)
#if __has_include("util/buildinfo_gen.h")
#define LUMEN_HAVE_BUILDINFO 1
#include "util/buildinfo_gen.h"
#endif
#endif

const char *
lumen_build_describe(void)
{
#ifdef LUMEN_BUILD_COMMIT
   return LUMEN_BUILD_COMMIT;
#else
   return "unknown";
#endif
}

unsigned
lumen_build_number(void)
{
#ifdef LUMEN_BUILD_NUMBER
   return (unsigned) LUMEN_BUILD_NUMBER;
#else
   return 0;
#endif
}

const char *
lumen_build_date(void)
{
#ifdef LUMEN_BUILD_DATE
   return LUMEN_BUILD_DATE;
#else
   return "unknown";
#endif
}
