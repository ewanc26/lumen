#include "api/range_limits.h"

bool
lumen_range_request_ok(uint64_t start, uint64_t length, size_t max_response)
{
   return length > 0 && max_response > 0 && length <= (uint64_t) max_response &&
          start <= UINT64_MAX - length;
}

bool
lumen_range_body_ok(uint64_t length, size_t body_len)
{
   return length <= (uint64_t) SIZE_MAX && body_len == (size_t) length;
}
