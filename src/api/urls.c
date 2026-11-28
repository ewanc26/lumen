#include "api/urls.h"

#include <string.h>

#define PROFILE_CARD_PATH "/xrpc/place.stream.live.getProfileCard?id="

static bool
is_unreserved(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
}

static const char HEX[] = "0123456789ABCDEF";

bool
lumen_api_base_url_is_safe(const char *url, size_t max_len)
{
    if (!url || max_len == 0) {
        return false;
    }
    size_t len = strlen(url);
    if (len < 9 || len >= max_len || strncmp(url, "https://", 8) != 0) {
        return false;
    }

    const char *authority = url + 8;
    const char *end = authority;
    while (*end && *end != '/' && *end != '?' && *end != '#') {
        end++;
    }
    if (end == authority || *end == '?' || *end == '#') {
        return false;
    }

    for (const unsigned char *p = (const unsigned char *) url; *p; p++) {
        unsigned char c = *p;
        if (c <= 0x20 || c == 0x7f || c == '?' || c == '#' || c == '@' || c == '\\') {
            return false;
        }
    }
    return true;
}

bool
lumen_api_join_url(const char *base_url, const char *path, char *out, size_t out_size)
{
   if (!path || path[0] != '/' || !out || out_size == 0 ||
       !lumen_api_base_url_is_safe(base_url, out_size)) {
      return false;
   }
   for (const unsigned char *p = (const unsigned char *) path; *p; p++) {
      unsigned char c = *p;
      if (c <= 0x20 || c == 0x7f || c == '?' || c == '#' || c == '@' || c == '\\') {
         out[0] = '\0';
         return false;
      }
   }

   size_t base_len = strlen(base_url);
   while (base_len > 8 && base_url[base_len - 1] == '/') {
      base_len--;
   }
   size_t path_len = strlen(path);
   if (base_len + path_len >= out_size) {
      out[0] = '\0';
      return false;
   }
   memcpy(out, base_url, base_len);
   memcpy(out + base_len, path, path_len);
   out[base_len + path_len] = '\0';
   return true;
}

bool
lumen_api_profile_card_url(const char *base_url, const char *id, char *out,
                           size_t out_size)
{
    if (!base_url || !id || !out || out_size == 0 || id[0] == '\0' ||
        strncmp(base_url, "https://", 8) != 0) {
        return false;
    }

    size_t base_len = strlen(base_url);
    while (base_len > 8 && base_url[base_len - 1] == '/') {
        base_len--;
    }
    size_t path_len = strlen(PROFILE_CARD_PATH);
    if (base_len + path_len >= out_size) {
        return false;
    }

    memcpy(out, base_url, base_len);
    memcpy(out + base_len, PROFILE_CARD_PATH, path_len);
    size_t used = base_len + path_len;

    for (const unsigned char *p = (const unsigned char *) id; *p; p++) {
        size_t step = is_unreserved(*p) ? 1 : 3;
        if (step + used + 1 > out_size) {
            out[0] = '\0';
            return false;
        }
        if (step == 1) {
            out[used++] = (char) *p;
        } else {
            out[used++] = '%';
            out[used++] = HEX[*p >> 4];
            out[used++] = HEX[*p & 0x0F];
        }
    }
    out[used] = '\0';
    return true;
}

size_t
lumen_api_use_profile_cards(lumen_creator_list *creators, const char *base_url)
{
    if (!creators || !base_url) {
        return 0;
    }

    size_t filled = 0;
    for (size_t i = 0; i < creators->count && i < LUMEN_MAX_CREATORS; i++) {
        lumen_creator *creator = &creators->items[i];
        if (strncmp(creator->avatar, "http://", 7) == 0 ||
            strncmp(creator->avatar, "https://", 8) == 0) {
            continue;
        }
        const char *id = creator->handle[0] ? creator->handle : creator->did;
        if (lumen_api_profile_card_url(base_url, id, creator->avatar,
                                       sizeof(creator->avatar))) {
            filled++;
        } else {
            /* A bare blob CID is not a fetchable URL; do not offer it to the
             * image cache, which would request a meaningless path. */
            creator->avatar[0] = '\0';
        }
    }
    return filled;
}
