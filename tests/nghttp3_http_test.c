/*
 * nghttp3
 *
 * Copyright (c) 2020 nghttp3 contributors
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
#include "nghttp3_http_test.h"

#include <stdio.h>
#include <assert.h>

#include "nghttp3_http.h"
#include "nghttp3_macro.h"
#include "nghttp3_test_helper.h"

static const MunitTest tests[] = {
  munit_void_test(test_nghttp3_pri_parse_priority),
  munit_void_test(test_nghttp3_pri_parse_priority2),
  munit_void_test(test_nghttp3_check_header_value),
  munit_void_test(test_nghttp3_check_header_name),
  munit_test_end(),
};

const MunitSuite http_suite = {
  .prefix = "/http",
  .tests = tests,
};

void test_nghttp3_pri_parse_priority(void) {
  int rv;

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)-1, ==, pri.urgency);
    assert_uint8(UINT8_MAX, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=1";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)1, ==, pri.urgency);
    assert_uint8(UINT8_MAX, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)-1, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=?0";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)-1, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=7,i";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)7, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=0,i=?0";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)0, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=3, i";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)3, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=0, i, i=?0, u=6";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)6, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=0,";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=0, ";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=?1";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)-1, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=?2";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=?";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=-1";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "u=8";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] =
      "i=?0, u=1, a=(x y z), u=2; i=?0;foo=\",,,\", i=?1;i=?0; u=6";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)2, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = {'u', '='};

    rv = nghttp3_pri_parse_priority(&pri, v, sizeof(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "i=1";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = {
      .urgency = (uint32_t)-1,
      .inc = UINT8_MAX,
    };
    static const uint8_t v[] = "ii=1, u=7";

    rv = nghttp3_pri_parse_priority(&pri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)7, ==, pri.urgency);
    assert_uint8(UINT8_MAX, ==, pri.inc);
  }
}

void test_nghttp3_pri_parse_priority2(void) {
  static const nghttp3_pri defpri = {
    .urgency = NGHTTP3_DEFAULT_URGENCY,
  };
  int rv;

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=1";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)1, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=?0";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=7,i";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)7, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=0,i=?0";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)0, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=3, i";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)3, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=0, i, i=?0, u=6";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)6, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=0,";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=0, ";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=?1";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=?2";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=?";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=-1";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "u=8";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] =
      "i=?0, u=1, a=(x y z), u=2; i=?0;foo=\",,,\", i=?1;i=?0; u=6";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)2, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = {'u', '='};

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, sizeof(v));

    assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "i=1";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32(defpri.urgency, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    nghttp3_pri pri = defpri;
    static const uint8_t v[] = "ii=1, u=7";

    rv = nghttp3_pri_parse_priority2(&pri, &defpri, v, nghttp3_strlen_lit(v));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)7, ==, pri.urgency);
    assert_uint8(defpri.inc, ==, pri.inc);
  }

  {
    static const nghttp3_pri ini = {
      .urgency = 5,
      .inc = 1,
    };
    nghttp3_pri pri = ini;
    static const char *v[] = {
      "u=1,i=?0",
      "u=8",
      "i=1",
    };

    rv = nghttp3_pri_parse_priority2(&pri, &ini, (const uint8_t *)v[0],
                                     strlen(v[0]));

    assert_int(0, ==, rv);
    assert_uint32((uint32_t)1, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);

    rv = nghttp3_pri_parse_priority2(&pri, &ini, (const uint8_t *)v[1],
                                     strlen(v[1]));

    assert_int(0, ==, rv);
    assert_uint32(5, ==, pri.urgency);
    assert_uint8(0, ==, pri.inc);

    rv = nghttp3_pri_parse_priority2(&pri, &ini, (const uint8_t *)v[2],
                                     strlen(v[2]));

    assert_int(0, ==, rv);
    assert_uint32(5, ==, pri.urgency);
    assert_uint8(1, ==, pri.inc);
  }
}

#define check_header_value(S)                                                  \
  nghttp3_check_header_value((const uint8_t *)(S), nghttp3_strlen_lit(S))

void test_nghttp3_check_header_value(void) {
  static const uint8_t goodval[] = {'a', 'b', 0x80U, 'c', 0xFFU, 'd'};
  static const uint8_t badval1[] = {'a', 0x1FU, 'b'};
  static const uint8_t badval2[] = {'a', 0x7FU, 'b'};
  uint8_t tmpl[65], t[sizeof(tmpl)];
  uint8_t b;

  assert_true(check_header_value("!|}~"));
  assert_false(check_header_value(" !|}~"));
  assert_false(check_header_value("!|}~ "));
  assert_false(check_header_value("\t!|}~"));
  assert_false(check_header_value("!|}~\t"));
  assert_true(nghttp3_check_header_value(goodval, sizeof(goodval)));
  assert_false(nghttp3_check_header_value(badval1, sizeof(badval1)));
  assert_false(nghttp3_check_header_value(badval2, sizeof(badval2)));
  assert_true(check_header_value(""));
  assert_false(check_header_value(" "));
  assert_false(check_header_value("\t"));
  assert_false(check_header_value("\x00"));

  memset(tmpl, '_', sizeof(tmpl));

  for (b = 0; b < 0x09; ++b) {
    memcpy(t, tmpl, sizeof(t));
    t[31] = b;

    assert_false(nghttp3_check_header_value(t, sizeof(t)));

    memcpy(t, tmpl, sizeof(t));
    t[32] = b;

    assert_false(nghttp3_check_header_value(t, sizeof(t)));

    memcpy(t, tmpl, sizeof(t));
    t[64] = b;

    assert_false(nghttp3_check_header_value(t, sizeof(t)));
  }

  memcpy(t, tmpl, sizeof(t));
  t[32] = '\t';

  assert_true(nghttp3_check_header_value(t, sizeof(t)));

  for (b = 0x0A; b < 0x20; ++b) {
    memcpy(t, tmpl, sizeof(t));
    t[32] = b;

    assert_false(nghttp3_check_header_value(t, sizeof(t)));
  }

  memcpy(t, tmpl, sizeof(t));
  t[32] = 0x7F;

  assert_false(nghttp3_check_header_value(t, sizeof(t)));
}

#define check_header_name(S)                                                   \
  nghttp3_check_header_name((const uint8_t *)(S), nghttp3_strlen_lit(S))

void test_nghttp3_check_header_name(void) {
  assert_false(check_header_name(""));
  assert_false(check_header_name(":"));
  assert_true(check_header_name("a"));
  assert_true(check_header_name(":a"));
  assert_false(check_header_name("000\xFC"));
  assert_false(check_header_name(":\xFC"));
  assert_false(check_header_name(":000\xFC"));
  assert_false(check_header_name("foO"));
  assert_false(check_header_name(":Foo"));
}
