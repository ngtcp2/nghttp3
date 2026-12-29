/*
 * nghttp3
 *
 * Copyright (c) 2019 nghttp3 contributors
 * Copyright (c) 2013 nghttp2 contributors
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 * NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE
 * LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION
 * OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
 * WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
#include "nghttp3_qpack_huffman.h"

#include <string.h>
#include <assert.h>
#include <stdio.h>

#include "nghttp3_conv.h"
#include "nghttp3_macro.h"

size_t nghttp3_qpack_huffman_encode_count(const uint8_t *src, size_t len) {
  size_t i;
  size_t nbits = 0;

  for (i = 0; i < len; ++i) {
    nbits += huffman_sym_table[src[i]].nbits;
  }
  /* pad the prefix of EOS (256) */
  return (nbits + 7) / 8;
}

uint8_t *nghttp3_qpack_huffman_encode(uint8_t *dest, const uint8_t *src,
                                      size_t srclen) {
  const nghttp3_qpack_huffman_sym *sym;
  const uint8_t *end = src + srclen;
  uint64_t code = 0;
  size_t nbits = 0;
  uint32_t x;

  for (; src != end;) {
    sym = &huffman_sym_table[*src++];
    code |= (uint64_t)sym->code << (32 - nbits);
    nbits += sym->nbits;
    if (nbits < 32) {
      continue;
    }
    x = htonl((uint32_t)(code >> 32));
    memcpy(dest, &x, 4);
    dest += 4;
    code <<= 32;
    nbits -= 32;
  }

  for (; nbits >= 8;) {
    *dest++ = (uint8_t)(code >> 56);
    code <<= 8;
    nbits -= 8;
  }

  if (nbits) {
    *dest++ = (uint8_t)((uint8_t)(code >> 56) | ((1 << (8 - nbits)) - 1));
  }

  return dest;
}

void nghttp3_qpack_huffman_decode_context_init(
  nghttp3_qpack_huffman_decode_context *ctx) {
  *ctx = (nghttp3_qpack_huffman_decode_context){0};
}

static nghttp3_ssize qpack_huffman_decode_fsm(uint8_t *dest, const uint8_t *src,
                                              const uint8_t *end) {
  uint8_t *p = dest;
  nghttp3_qpack_huffman_decode_node t = {
    .flags = NGHTTP3_QPACK_HUFFMAN_FLAG_ACCEPTED,
  };
  uint8_t c;

  /* We use the decoding algorithm described in
      - http://graphics.ics.uci.edu/pub/Prefix.pdf [!!! NO LONGER VALID !!!]
      - https://ics.uci.edu/~dan/pubs/Prefix.pdf
      - https://github.com/nghttp2/nghttp2/files/15141264/Prefix.pdf */
  for (; src != end;) {
    c = *src++;
    t = qpack_huffman_decode_table[t.fstate][c >> 4];
    if (t.flags & NGHTTP3_QPACK_HUFFMAN_FLAG_SYM) {
      *p++ = t.sym;
    }

    t = qpack_huffman_decode_table[t.fstate][c & 0xFU];
    if (t.flags & NGHTTP3_QPACK_HUFFMAN_FLAG_SYM) {
      *p++ = t.sym;
    }
  }

  if (!(t.flags & NGHTTP3_QPACK_HUFFMAN_FLAG_ACCEPTED)) {
    return NGHTTP3_ERR_QPACK_FATAL;
  }

  return p - dest;
}

static uint64_t load_uint64be(const uint8_t *src) {
  uint64_t dest;

  memcpy(&dest, src, sizeof(dest));

  return nghttp3_ntohl64(dest);
}

static size_t qpack_huffman_twlv_decode_long(uint32_t bits, uint8_t *psym) {
  size_t i;
  const nghttp3_qpack_huffman_twlv_long_code *l;

  for (i = 0; i < 14; ++i) {
    l = &qpack_huffman_twlv_long_code_table[i];

    if (bits <= l->limit) {
      *psym = qpack_huffman_twlv_long_code_syms[l->idx + ((bits - l->base) >>
                                                          (32 - l->nbits))];
      return l->nbits;
    }
  }

  /* EOS */
  return 0;
}

nghttp3_ssize
nghttp3_qpack_huffman_decode(nghttp3_qpack_huffman_decode_context *ctx,
                             uint8_t *dest, const uint8_t *src, size_t srclen,
                             int fin) {
  uint64_t bits;
  size_t nbits;
  size_t i;
  const uint8_t *end = src + srclen;
  const nghttp3_qpack_huffman_twlv_node *ent;
  uint8_t *p = dest;
  uint8_t sym;
  size_t nbread;
  nghttp3_qpack_huffman_decode_node t;
  /* FSM state after r bits, indexed by (1 << r) | bits.  The first
     index is just the filler and not used. */
  static const uint8_t start[] = {
    0, 0, 1, 22, 2, 9, 23, 40, 3, 6, 10, 15, 24, 31, 41, 56,
  };
  uint64_t x;
  size_t idx, left, n;
  uint8_t r;

  if (fin && srclen < 8 && ctx->nbits == 0) {
    return qpack_huffman_decode_fsm(dest, src, end);
  }

  bits = ctx->bits;
  nbits = ctx->nbits;

  for (; src != end;) {
    left = (size_t)(end - src);

    if (left >= 8) {
      bits |= load_uint64be(src) >> nbits;
      src += (63 - nbits) >> 3;
      nbits |= 56;
    } else {
      if (srclen >= 8) {
        /* Load the last 8 bytes, and discard the bytes before src. */
        x = load_uint64be(end - 8) << (64 - 8 * left);
      } else {
        x = 0;

        for (i = 0; i < left; ++i) {
          x |= (uint64_t)src[i] << (56 - 8 * i);
        }
      }

      bits |= x >> nbits;
      n = nghttp3_min((63 - nbits) >> 3, left);
      src += n;
      nbits += 8 * n;

      /* There was room for another byte, which means that src == end.
         Otherwise, we have at least 56 bits, which are enough for the
         4 lookups below. */
      if (nbits < 56) {
        break;
      }
    }

    for (i = 0; i < 4; ++i) {
      ent = &qpack_huffman_twlv_table[bits >> 52];
      if (ent->n == 0) {
        goto long_code;
      }

      memcpy(p, ent->syms, 2);
      p += ent->n;
      bits <<= ent->nbits;
      nbits -= ent->nbits;
    }

    continue;

  long_code:
    if (nbits < 30) {
      continue;
    }

    nbread = qpack_huffman_twlv_decode_long((uint32_t)(bits >> 32), &sym);
    if (nbread == 0) {
      return NGHTTP3_ERR_QPACK_FATAL;
    }

    *p++ = sym;
    bits <<= nbread;
    nbits -= nbread;
  }

  if (!fin) {
    *ctx = (nghttp3_qpack_huffman_decode_context){
      .bits = bits,
      .nbits = nbits,
    };

    return p - dest;
  }

  /* A lookup consumes at most 12 bits.  Requiring 20 bits leaves at
     least 8 bits, which produce at least 1 more byte in the estimated
     decoded length.  Therefore, writing 2 bytes is always safe even
     if only 1 symbol is decoded.  A long code is left to FSM. */
  for (; nbits >= 20;) {
    ent = &qpack_huffman_twlv_table[bits >> 52];
    if (ent->n == 0) {
      break;
    }

    memcpy(p, ent->syms, 2);
    p += ent->n;
    bits <<= ent->nbits;
    nbits -= ent->nbits;
  }

  /* Decode the remaining bits with FSM, which also verifies the end
     of the string.  FSM processes 4 bits at a time, so consume the
     first nbits % 4 bits with the start table.  They never produce a
     symbol because the shortest code is 5 bits. */
  r = nbits & 3;
  idx = (1U << r) | (size_t)((bits >> 1) >> (63 - r));
  bits <<= r;

  t = (nghttp3_qpack_huffman_decode_node){
    .fstate = start[idx],
    /* accepted if all r bits are 1, or r == 0 */
    .flags = (idx & (idx + 1)) == 0 ? NGHTTP3_QPACK_HUFFMAN_FLAG_ACCEPTED : 0,
  };

  for (nbits >>= 2; nbits; --nbits, bits <<= 4) {
    t = qpack_huffman_decode_table[t.fstate][bits >> 60];
    if (t.flags & NGHTTP3_QPACK_HUFFMAN_FLAG_SYM) {
      *p++ = t.sym;
    }
  }

  if (!(t.flags & NGHTTP3_QPACK_HUFFMAN_FLAG_ACCEPTED)) {
    return NGHTTP3_ERR_QPACK_FATAL;
  }

  return p - dest;
}
