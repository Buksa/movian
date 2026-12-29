#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "htsmsg/htsbuf.h"
#include "networking/websocket.h"

#define MAX_PAYLOAD (10U * 1024U * 1024U)

static const uint8_t *input;
static size_t input_size;
static size_t input_offset;
static int callback_count;
static int callback_len;
static uint8_t callback_first;
static uint8_t callback_last;

void *mymalloc(size_t size) { return malloc(size); }
void *myrealloc(void *ptr, size_t size) { return realloc(ptr, size); }

size_t
htsbuf_peek(htsbuf_queue_t *q, void *buf, size_t len)
{
  if(len > q->hq_size)
    len = q->hq_size;
  if(len > input_size - input_offset)
    len = input_size - input_offset;
  memcpy(buf, input + input_offset, len);
  return len;
}

size_t
htsbuf_drop(htsbuf_queue_t *q, size_t len)
{
  if(len > q->hq_size)
    len = q->hq_size;
  input_offset += len;
  q->hq_size -= len;
  return len;
}

size_t
htsbuf_read(htsbuf_queue_t *q, void *buf, size_t len)
{
  if(len > q->hq_size)
    len = q->hq_size;
  if(len > input_size - input_offset)
    len = input_size - input_offset;
  memcpy(buf, input + input_offset, len);
  input_offset += len;
  q->hq_size -= len;
  return len;
}

static int
on_message(void *opaque, int opcode, uint8_t *data, int len)
{
  (void)opaque;
  if(opcode != 2)
    return 1;
  callback_count++;
  callback_len = len;
  callback_first = len ? data[0] : 0;
  callback_last = len ? data[len - 1] : 0;
  return 0;
}

static size_t
append_header(uint8_t *dst, int opcode, int fin, uint64_t len)
{
  dst[0] = (fin ? 0x80 : 0) | opcode;
  if(len <= 125) {
    dst[1] = len;
    return 2;
  }
  if(len <= 65535) {
    dst[1] = 126;
    dst[2] = len >> 8;
    dst[3] = len;
    return 4;
  }
  dst[1] = 127;
  for(int i = 0; i < 8; i++)
    dst[2 + i] = len >> (56 - 8 * i);
  return 10;
}

static int
parse(uint8_t *bytes, size_t size, websocket_state_t *ws)
{
  htsbuf_queue_t q = {0};
  input = bytes;
  input_size = size;
  input_offset = 0;
  q.hq_size = size;
  callback_count = 0;
  callback_len = 0;
  callback_first = 0;
  callback_last = 0;
  return websocket_parse(&q, on_message, NULL, ws);
}

static void
reset_state(websocket_state_t *ws)
{
  free(ws->packet);
  memset(ws, 0, sizeof(*ws));
}

static int
expect(const char *name, int condition)
{
  if(condition)
    return 0;
  fprintf(stderr, "FAIL: %s\n", name);
  return 1;
}

static int
test_frame_over_limit(void)
{
  websocket_state_t ws = {0};
  uint8_t header[10];
  append_header(header, 2, 1, (uint64_t)MAX_PAYLOAD + 1);
  int failed = expect("frame over limit is rejected",
                      parse(header, sizeof(header), &ws) == 1 &&
                      callback_count == 0 && ws.packet_size == 0);
  reset_state(&ws);
  return failed;
}

static int
test_negative_length(void)
{
  websocket_state_t ws = {0};
  uint8_t header[10];
  append_header(header, 2, 1, UINT64_C(0x8000000000000000));
  int failed = expect("negative length encoding is rejected",
                      parse(header, sizeof(header), &ws) == 1 &&
                      callback_count == 0 && ws.packet_size == 0);
  reset_state(&ws);
  return failed;
}

static int
test_joined_message_over_limit(void)
{
  websocket_state_t ws = {0};
  uint8_t *joined = malloc((size_t)MAX_PAYLOAD + 13);
  if(joined == NULL)
    return 2;
  size_t off = append_header(joined, 2, 0, MAX_PAYLOAD);
  memset(joined + off, 'a', MAX_PAYLOAD);
  off += MAX_PAYLOAD;
  off += append_header(joined + off, 0, 1, 1);
  joined[off++] = 'b';
  int failed = expect("joined message over limit is rejected",
                      parse(joined, off, &ws) == 1 && callback_count == 0 &&
                      ws.packet_size == (int)MAX_PAYLOAD);
  reset_state(&ws);
  free(joined);
  return failed;
}

static int
test_single_message(void)
{
  websocket_state_t ws = {0};
  uint8_t frame[] = {0x82, 3, 'o', 'n', 'e'};
  int failed = expect("normal single message is delivered",
                      parse(frame, sizeof(frame), &ws) == 0 &&
                      callback_count == 1 && callback_len == 3 &&
                      callback_first == 'o' && callback_last == 'e');
  reset_state(&ws);
  return failed;
}

static int
test_fragmented_message(void)
{
  websocket_state_t ws = {0};
  uint8_t frames[] = {0x02, 2, 'o', 'n', 0x80, 3, 'e', '!', '!'};
  int failed = expect("normal fragmented message is delivered",
                      parse(frames, sizeof(frames), &ws) == 0 &&
                      callback_count == 1 && callback_len == 5 &&
                      callback_first == 'o' && callback_last == '!');
  reset_state(&ws);
  return failed;
}

static int
test_message_exactly_at_limit(void)
{
  websocket_state_t ws = {0};
  uint8_t *frame = malloc((size_t)MAX_PAYLOAD + 10);
  if(frame == NULL)
    return 2;
  size_t off = append_header(frame, 2, 1, MAX_PAYLOAD);
  memset(frame + off, 'x', MAX_PAYLOAD);
  off += MAX_PAYLOAD;
  int failed = expect("message exactly at limit is delivered",
                      parse(frame, off, &ws) == 0 && callback_count == 1 &&
                      callback_len == (int)MAX_PAYLOAD &&
                      callback_first == 'x' && callback_last == 'x');
  reset_state(&ws);
  free(frame);
  return failed;
}

typedef int (*test_fn_t)(void);
typedef struct {
  const char *name;
  test_fn_t fn;
} test_case_t;

int
main(int argc, char **argv)
{
  const test_case_t cases[] = {
    {"frame-over-limit", test_frame_over_limit},
    {"negative-length", test_negative_length},
    {"joined-over-limit", test_joined_message_over_limit},
    {"single", test_single_message},
    {"fragmented", test_fragmented_message},
    {"exact-limit", test_message_exactly_at_limit},
  };
  int failures = 0;
  int ran = 0;
  for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
    if(argc > 1 && strcmp(argv[1], cases[i].name))
      continue;
    ran++;
    int failed = cases[i].fn();
    if(!failed)
      printf("PASS: %s\n", cases[i].name);
    failures += failed;
  }
  if(ran == 0) {
    fprintf(stderr, "usage: %s [frame-over-limit|negative-length|joined-over-limit|single|fragmented|exact-limit]\n", argv[0]);
    return 2;
  }
  return failures ? 1 : 0;
}
