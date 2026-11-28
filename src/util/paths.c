#include "util/paths.h"
#include "util/log.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef __WIIU__
#include <whb/sdcard.h>
#endif

/* Aroma mounts a WUHB's payload at /vol/content. The SD paths cover a bare
 * RPX launched during development. */
static const char *const CONTENT_CANDIDATES[] = {
   "fs:/vol/content",
   "/vol/content",
   "fs:/vol/external01/wiiu/apps/lumen/content",
   "fs:/vol/external01/wiiu/apps/lumen",
   "content",
};

static char s_content_root[LUMEN_PATH_MAX];
static char s_data_root[LUMEN_PATH_MAX];
static bool s_have_content;
static bool s_have_data;
static bool s_sd_mounted;

static bool
join(char *out, size_t out_size, const char *root, const char *relative)
{
   int n;
   if (!out || !out_size || !root) {
      return false;
   }
   n = relative && relative[0]
           ? snprintf(out, out_size, "%s/%s", root, relative)
           : snprintf(out, out_size, "%s", root);
   return n > 0 && (size_t) n < out_size;
}

static bool
exists(const char *path)
{
   FILE *f = fopen(path, "rb");
   if (!f) {
      return false;
   }
   fclose(f);
   return true;
}

bool
lumen_paths_init(void)
{
   size_t i;

#ifdef __WIIU__
   s_sd_mounted = WHBMountSdCard();
#endif

   for (i = 0; i < sizeof(CONTENT_CANDIDATES) / sizeof(CONTENT_CANDIDATES[0]); i++) {
      char marker[LUMEN_PATH_MAX];
      if (join(marker, sizeof(marker), CONTENT_CANDIDATES[i], LUMEN_CONTENT_MARKER) &&
          exists(marker)) {
         snprintf(s_content_root, sizeof(s_content_root), "%s", CONTENT_CANDIDATES[i]);
         s_have_content = true;
         break;
      }
   }

#ifdef __WIIU__
   if (s_sd_mounted) {
      const char *mount = WHBGetSdCardMountPath();
      if (mount && mount[0] && join(s_data_root, sizeof(s_data_root), mount, "wiiu/apps/lumen")) {
         mkdir(s_data_root, 0777);
         s_have_data = true;
      }
   }
#else
   snprintf(s_data_root, sizeof(s_data_root), ".");
   s_have_data = true;
#endif

   if (!s_have_data && s_have_content) {
      snprintf(s_data_root, sizeof(s_data_root), "%s", s_content_root);
      s_have_data = true;
   }

   return s_have_content;
}

void
lumen_paths_shutdown(void)
{
#ifdef __WIIU__
   if (s_sd_mounted) {
      WHBUnmountSdCard();
      s_sd_mounted = false;
   }
#endif
   s_have_content = false;
   s_have_data = false;
}

void
lumen_paths_log(void)
{
   LUMEN_LOGI("content root: %s", s_have_content ? s_content_root : "not found");
   LUMEN_LOGI("data root: %s", s_have_data ? s_data_root : "not found");
}

bool
lumen_content_path(char *out, size_t out_size, const char *relative)
{
   return s_have_content && join(out, out_size, s_content_root, relative);
}

bool
lumen_data_path(char *out, size_t out_size, const char *relative)
{
   return s_have_data && join(out, out_size, s_data_root, relative);
}
