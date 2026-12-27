#include <stdint.h>
#include <stdio.h>

#include "main.h"
#include "backend/backend.h"

#undef INITME
#define INITME(...)
#undef BE_REGISTER
#define BE_REGISTER(name)

#ifndef STPP_SOURCE
#define STPP_SOURCE "../../../src/api/stpp.c"
#endif
#include STPP_SOURCE

static int observed_flags;

prop_t *
prop_get_global(void)
{
  return NULL;
}

#ifdef PROP_SUB_RECORD_SOURCE
prop_sub_t *
prop_subscribe_ex(const char *file, int line, int flags, ...)
{
  (void)file;
  (void)line;
  observed_flags = flags;
  return (prop_sub_t *)1;
}
#else
prop_sub_t *
prop_subscribe(int flags, ...)
{
  observed_flags = flags;
  return (prop_sub_t *)1;
}
#endif

struct prop_courier *asyncio_courier;

int
main(void)
{
  stpp_t stpp = {0};
  stpp_cmd_sub(&stpp, 1, 0, NULL, UINT16_MAX, NULL, stpp_sub_binary);
  int expected = PROP_SUB_ALT_PATH | (UINT16_MAX & ~PROP_SUB_INTERNAL);
  if(observed_flags != expected) {
    fprintf(stderr, "FAIL: prop_subscribe received 0x%x, expected 0x%x\n",
            observed_flags, expected);
    return 1;
  }
  puts("STPP subscription flags reaching prop_subscribe: PASS");
  return 0;
}
