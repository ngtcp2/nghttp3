/*
 * nghttp3
 *
 * Copyright (c) 2019 nghttp3 contributors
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
#include "nghttp3_conn_test.h"

#include <stdio.h>
#include <assert.h>

#include "nghttp3_conn.h"
#include "nghttp3_macro.h"
#include "nghttp3_conv.h"
#include "nghttp3_frame.h"
#include "nghttp3_vec.h"
#include "nghttp3_test_helper.h"
#include "nghttp3_http.h"
#include "nghttp3_str.h"
#include "nghttp3_settings.h"
#include "nghttp3_wt.h"

static const MunitTest tests[] = {
  munit_void_test(test_nghttp3_conn_read_control),
  munit_void_test(test_nghttp3_conn_write_control),
  munit_void_test(test_nghttp3_conn_submit_request),
  munit_void_test(test_nghttp3_conn_http_request),
  munit_void_test(test_nghttp3_conn_http_resp_header),
  munit_void_test(test_nghttp3_conn_http_req_header),
  munit_void_test(test_nghttp3_conn_http_content_length),
  munit_void_test(test_nghttp3_conn_http_content_length_mismatch),
  munit_void_test(test_nghttp3_conn_http_non_final_response),
  munit_void_test(test_nghttp3_conn_http_trailers),
  munit_void_test(test_nghttp3_conn_http_ignore_content_length),
  munit_void_test(test_nghttp3_conn_http_record_request_method),
  munit_void_test(test_nghttp3_conn_http_error),
  munit_void_test(test_nghttp3_conn_qpack_blocked_stream),
  munit_void_test(test_nghttp3_conn_qpack_decoder_cancel_stream),
  munit_void_test(test_nghttp3_conn_just_fin),
  munit_void_test(test_nghttp3_conn_submit_response_read_blocked),
  munit_void_test(test_nghttp3_conn_submit_info),
  munit_void_test(test_nghttp3_conn_recv_uni),
  munit_void_test(test_nghttp3_conn_recv_goaway),
  munit_void_test(test_nghttp3_conn_shutdown_server),
  munit_void_test(test_nghttp3_conn_shutdown_client),
  munit_void_test(test_nghttp3_conn_priority_update),
  munit_void_test(test_nghttp3_conn_request_priority),
  munit_void_test(test_nghttp3_conn_set_stream_priority),
  munit_void_test(test_nghttp3_conn_shutdown_stream_read),
  munit_void_test(test_nghttp3_conn_stream_data_overflow),
  munit_void_test(test_nghttp3_conn_get_frame_payload_left),
  munit_void_test(test_nghttp3_conn_update_ack_offset),
  munit_void_test(test_nghttp3_conn_set_client_stream_priority),
  munit_void_test(test_nghttp3_conn_rx_http_state),
  munit_void_test(test_nghttp3_conn_push),
  munit_void_test(test_nghttp3_conn_recv_origin),
  munit_void_test(test_nghttp3_conn_write_origin),
  munit_void_test(test_nghttp3_conn_recv_unknown_frame),
  munit_void_test(test_nghttp3_conn_recv_invalid_field),
  munit_void_test(test_nghttp3_conn_get_stream_user_data),
  munit_void_test(test_nghttp3_conn_is_stream_flushed),
  munit_void_test(test_nghttp3_conn_close_stream),
  munit_void_test(test_nghttp3_conn_close_stream2),
  munit_void_test(test_nghttp3_conn_max_field_section_size),
  munit_void_test(test_nghttp3_conn_qpack_encoder_stream_limit),
  munit_void_test(test_nghttp3_conn_qenc_blocked_stream),
  munit_void_test(test_nghttp3_conn_writev_stream_read_blocked),
  munit_void_test(test_nghttp3_conn_wt_client),
  munit_void_test(test_nghttp3_conn_wt_server),
  munit_void_test(test_nghttp3_conn_wt_read_capsule),
  munit_void_test(test_nghttp3_conn_wt_pri),
  munit_test_end(),
};

const MunitSuite conn_suite = {
  .prefix = "/conn",
  .tests = tests,
};

static uint8_t nulldata[4096];

static const nghttp3_nv req_nva[] = {
  MAKE_NV(":scheme", "https"),
  MAKE_NV(":method", "GET"),
  MAKE_NV(":authority", "example.com"),
  MAKE_NV(":path", "/"),
};

static const nghttp3_nv resp_nva[] = {
  MAKE_NV(":status", "200"),
  MAKE_NV("server", "nghttp3"),
};

static const nghttp3_nv resp_not_found_nva[] = {
  MAKE_NV(":status", "404"),
  MAKE_NV("server", "nghttp3"),
};

typedef struct {
  struct {
    size_t nblock;
    size_t left;
    size_t step;
  } data;
  struct {
    size_t ncalled;
    uint64_t acc;
  } ack;
  struct {
    size_t ncalled;
    int64_t stream_id;
    uint64_t app_error_code;
  } stop_sending_cb;
  struct {
    size_t ncalled;
    int64_t stream_id;
    uint64_t app_error_code;
  } reset_stream_cb;
  struct {
    size_t ncalled;
    int64_t id;
  } shutdown_cb;
  struct {
    size_t consumed_total;
  } deferred_consume_cb;
  struct {
    size_t ncalled;
    nghttp3_settings settings;
  } recv_settings_cb;
  struct {
    size_t ncalled;
    nghttp3_proto_settings settings;
  } recv_settings2_cb;
  struct {
    size_t ncalled;
  } end_headers_cb;
  struct {
    size_t ncalled;
  } recv_trailer_cb;
  struct {
    size_t ncalled;
  } end_trailers_cb;
  struct {
    size_t ncalled;
  } end_stream_cb;
  struct {
    const nghttp3_vec *origin_list;
    size_t origin_listlen;
    size_t offset;
  } recv_origin_cb;
  struct {
    int64_t stream_id;
    uint64_t app_error_code;
    size_t ncalled;
  } stream_close;
  struct {
    uint32_t flags;
    int64_t stream_id;
    uint64_t rx_app_error_code;
    uint64_t tx_app_error_code;
    size_t ncalled;
  } stream_close2;
  struct {
    int64_t session_id;
    int64_t stream_id;
    size_t ncalled;
  } wt_data_stream_open;
  struct {
    int64_t session_id;
    uint32_t wt_error_code;
    uint8_t error_msg[1024];
    size_t error_msglen;
    size_t ncalled;
  } recv_wt_close_session;
} userdata;

typedef struct {
  size_t left;
  size_t step;
} step_reader;

static int acked_stream_data(nghttp3_conn *conn, int64_t stream_id,
                             uint64_t datalen, void *user_data,
                             void *stream_user_data) {
  userdata *ud = user_data;

  (void)conn;
  (void)stream_id;
  (void)stream_user_data;

  ++ud->ack.ncalled;
  ud->ack.acc += datalen;

  return 0;
}

static int begin_headers(nghttp3_conn *conn, int64_t stream_id, void *user_data,
                         void *stream_user_data) {
  (void)conn;
  (void)stream_id;
  (void)stream_user_data;
  (void)user_data;
  return 0;
}

static int recv_header(nghttp3_conn *conn, int64_t stream_id, int32_t token,
                       nghttp3_rcbuf *name, nghttp3_rcbuf *value, uint8_t flags,
                       void *user_data, void *stream_user_data) {
  (void)conn;
  (void)stream_id;
  (void)token;
  (void)name;
  (void)value;
  (void)flags;
  (void)stream_user_data;
  (void)user_data;
  return 0;
}

static int end_headers(nghttp3_conn *conn, int64_t stream_id, int fin,
                       void *user_data, void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_id;
  (void)fin;
  (void)stream_user_data;

  ++ud->end_headers_cb.ncalled;

  return 0;
}

static int end_headers_404(nghttp3_conn *conn, int64_t stream_id, int fin,
                           void *user_data, void *stream_user_data) {
  const nghttp3_nv nva[] = {
    MAKE_NV(":status", "404"),
  };
  int rv;
  (void)fin;
  (void)stream_user_data;
  (void)user_data;

  rv = nghttp3_conn_submit_response(conn, stream_id, nva, nghttp3_arraylen(nva),
                                    NULL);
  if (rv != 0) {
    return NGHTTP3_ERR_CALLBACK_FAILURE;
  }

  return 0;
}

static int recv_trailer(nghttp3_conn *conn, int64_t stream_id, int32_t token,
                        nghttp3_rcbuf *name, nghttp3_rcbuf *value,
                        uint8_t flags, void *user_data,
                        void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_id;
  (void)token;
  (void)name;
  (void)value;
  (void)flags;
  (void)stream_user_data;

  ++ud->recv_trailer_cb.ncalled;

  return 0;
}

static int end_trailers(nghttp3_conn *conn, int64_t stream_id, int fin,
                        void *user_data, void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_id;
  (void)fin;
  (void)stream_user_data;

  ++ud->end_trailers_cb.ncalled;

  return 0;
}

static int end_stream(nghttp3_conn *conn, int64_t stream_id, void *user_data,
                      void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_id;
  (void)stream_user_data;

  ++ud->end_stream_cb.ncalled;

  return 0;
}

static nghttp3_ssize empty_read_data(nghttp3_conn *conn, int64_t stream_id,
                                     nghttp3_vec *vec, size_t veccnt,
                                     uint32_t *pflags, void *user_data,
                                     void *stream_user_data) {
  (void)conn;
  (void)stream_id;
  (void)vec;
  (void)veccnt;
  (void)user_data;
  (void)stream_user_data;

  *pflags = NGHTTP3_DATA_FLAG_EOF | NGHTTP3_DATA_FLAG_NO_END_STREAM;

  return 0;
}

static nghttp3_ssize step_read_data(nghttp3_conn *conn, int64_t stream_id,
                                    nghttp3_vec *vec, size_t veccnt,
                                    uint32_t *pflags, void *user_data,
                                    void *stream_user_data) {
  userdata *ud = user_data;
  size_t n = nghttp3_min(ud->data.left, ud->data.step);

  (void)conn;
  (void)stream_id;
  (void)veccnt;
  (void)stream_user_data;

  ud->data.left -= n;
  if (ud->data.left == 0) {
    *pflags = NGHTTP3_DATA_FLAG_EOF;

    if (n == 0) {
      return 0;
    }
  }

  vec[0] = (nghttp3_vec){
    .base = nulldata,
    .len = n,
  };

  return 1;
}

static nghttp3_ssize
block_then_step_read_data(nghttp3_conn *conn, int64_t stream_id,
                          nghttp3_vec *vec, size_t veccnt, uint32_t *pflags,
                          void *user_data, void *stream_user_data) {
  userdata *ud = user_data;

  if (ud->data.nblock == 0) {
    return step_read_data(conn, stream_id, vec, veccnt, pflags, user_data,
                          stream_user_data);
  }

  --ud->data.nblock;

  return NGHTTP3_ERR_WOULDBLOCK;
}

static nghttp3_ssize
step_then_block_read_data(nghttp3_conn *conn, int64_t stream_id,
                          nghttp3_vec *vec, size_t veccnt, uint32_t *pflags,
                          void *user_data, void *stream_user_data) {
  nghttp3_ssize rv;

  rv = step_read_data(conn, stream_id, vec, veccnt, pflags, user_data,
                      stream_user_data);

  assert(rv >= 0);

  if (*pflags & NGHTTP3_DATA_FLAG_EOF) {
    *pflags &= (uint32_t)~NGHTTP3_DATA_FLAG_EOF;

    if (nghttp3_vec_len(vec, (size_t)rv) == 0) {
      return NGHTTP3_ERR_WOULDBLOCK;
    }
  }

  return rv;
}

static nghttp3_ssize stream_step_read_data(nghttp3_conn *conn,
                                           int64_t stream_id, nghttp3_vec *vec,
                                           size_t veccnt, uint32_t *pflags,
                                           void *user_data,
                                           void *stream_user_data) {
  step_reader *sr = stream_user_data;
  size_t n = nghttp3_min(sr->left, sr->step);

  (void)conn;
  (void)stream_id;
  (void)veccnt;
  (void)user_data;

  sr->left -= n;
  if (sr->left == 0) {
    *pflags = NGHTTP3_DATA_FLAG_EOF;

    if (n == 0) {
      return 0;
    }
  }

  vec[0] = (nghttp3_vec){
    .base = nulldata,
    .len = n,
  };

  return 1;
}

#if SIZE_MAX > UINT32_MAX
static nghttp3_ssize stream_data_overflow_read_data(
  nghttp3_conn *conn, int64_t stream_id, nghttp3_vec *vec, size_t veccnt,
  uint32_t *pflags, void *user_data, void *stream_user_data) {
  (void)conn;
  (void)stream_id;
  (void)veccnt;
  (void)pflags;
  (void)user_data;
  (void)stream_user_data;

  vec[0] = (nghttp3_vec){
    .base = nulldata,
    .len = NGHTTP3_MAX_VARINT + 1,
  };

  return 1;
}

static nghttp3_ssize stream_data_almost_overflow_read_data(
  nghttp3_conn *conn, int64_t stream_id, nghttp3_vec *vec, size_t veccnt,
  uint32_t *pflags, void *user_data, void *stream_user_data) {
  (void)conn;
  (void)stream_id;
  (void)veccnt;
  (void)pflags;
  (void)user_data;
  (void)stream_user_data;

  vec[0] = (nghttp3_vec){
    .base = nulldata,
    .len = NGHTTP3_MAX_VARINT,
  };

  return 1;
}
#endif /* SIZE_MAX > UINT32_MAX */

static nghttp3_ssize resume_stream_then_block_read_data(
  nghttp3_conn *conn, int64_t stream_id, nghttp3_vec *vec, size_t veccnt,
  uint32_t *pflags, void *user_data, void *stream_user_data) {
  int64_t *presume_stream_id = stream_user_data;
  int rv;

  (void)stream_id;
  (void)vec;
  (void)veccnt;
  (void)pflags;
  (void)user_data;

  rv = nghttp3_conn_resume_stream(conn, *presume_stream_id);
  if (rv != 0) {
    return NGHTTP3_ERR_CALLBACK_FAILURE;
  }

  return NGHTTP3_ERR_WOULDBLOCK;
}

static int stop_sending(nghttp3_conn *conn, int64_t stream_id,
                        uint64_t app_error_code, void *user_data,
                        void *stream_user_data) {
  userdata *ud = user_data;

  (void)conn;
  (void)stream_user_data;

  ++ud->stop_sending_cb.ncalled;
  ud->stop_sending_cb.stream_id = stream_id;
  ud->stop_sending_cb.app_error_code = app_error_code;

  return 0;
}

static int reset_stream(nghttp3_conn *conn, int64_t stream_id,
                        uint64_t app_error_code, void *user_data,
                        void *stream_user_data) {
  userdata *ud = user_data;

  (void)conn;
  (void)stream_user_data;

  ++ud->reset_stream_cb.ncalled;
  ud->reset_stream_cb.stream_id = stream_id;
  ud->reset_stream_cb.app_error_code = app_error_code;

  return 0;
}

static int conn_shutdown(nghttp3_conn *conn, int64_t id, void *user_data) {
  userdata *ud = user_data;

  (void)conn;

  ++ud->shutdown_cb.ncalled;
  ud->shutdown_cb.id = id;

  return 0;
}

static int deferred_consume(nghttp3_conn *conn, int64_t stream_id,
                            size_t consumed, void *user_data,
                            void *stream_user_data) {
  userdata *ud = user_data;

  (void)conn;
  (void)stream_user_data;
  (void)stream_id;

  ud->deferred_consume_cb.consumed_total += consumed;

  return 0;
}

static int recv_settings(nghttp3_conn *conn, const nghttp3_settings *settings,
                         void *user_data) {
  userdata *ud = user_data;
  (void)conn;

  ++ud->recv_settings_cb.ncalled;
  ud->recv_settings_cb.settings = *settings;

  return 0;
}

static int recv_settings2(nghttp3_conn *conn,
                          const nghttp3_proto_settings *settings,
                          void *user_data) {
  userdata *ud = user_data;
  (void)conn;

  ++ud->recv_settings2_cb.ncalled;
  ud->recv_settings2_cb.settings = *settings;

  return 0;
}

static int recv_origin(nghttp3_conn *conn, const uint8_t *origin,
                       size_t originlen, void *user_data) {
  userdata *ud = user_data;
  const nghttp3_vec *expected;
  (void)conn;

  assert_size(ud->recv_origin_cb.origin_listlen, >, ud->recv_origin_cb.offset);

  expected = &ud->recv_origin_cb.origin_list[ud->recv_origin_cb.offset];

  assert_memn_equal(expected->base, expected->len, origin, originlen);

  ++ud->recv_origin_cb.offset;

  return 0;
}

static void rand_cb(uint8_t *data, size_t datalen) {
  memset(data, 0xFE, datalen);
}

static int stream_close(nghttp3_conn *conn, int64_t stream_id,
                        uint64_t app_error_code, void *user_data,
                        void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_user_data;

  if (!ud) {
    return 0;
  }

  ud->stream_close.stream_id = stream_id;
  ud->stream_close.app_error_code = app_error_code;
  ++ud->stream_close.ncalled;

  return 0;
}

static int wt_data_stream_open(nghttp3_conn *conn, int64_t session_id,
                               int64_t stream_id, void *user_data,
                               void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_user_data;

  ++ud->wt_data_stream_open.ncalled;
  ud->wt_data_stream_open.session_id = session_id;
  ud->wt_data_stream_open.stream_id = stream_id;

  return 0;
}

static int wt_data_stream_end(nghttp3_conn *conn, int64_t stream_id,
                              void *user_data, void *stream_user_data) {
  userdata *ud = user_data;

  assert_size(0, <, ud->wt_data_stream_open.ncalled);
  assert_int64(stream_id, ==, ud->wt_data_stream_open.stream_id);

  return end_stream(conn, stream_id, user_data, stream_user_data);
}

static int stream_close2(nghttp3_conn *conn, uint32_t flags, int64_t stream_id,
                         uint64_t rx_app_error_code, uint64_t tx_app_error_code,
                         void *user_data, void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_user_data;

  if (!ud) {
    return 0;
  }

  ud->stream_close2.flags = flags;
  ud->stream_close2.stream_id = stream_id;
  ud->stream_close2.rx_app_error_code = rx_app_error_code;
  ud->stream_close2.tx_app_error_code = tx_app_error_code;
  ++ud->stream_close2.ncalled;

  return 0;
}

static int resume_stream_close2(nghttp3_conn *conn, uint32_t flags,
                                int64_t stream_id, uint64_t rx_app_error_code,
                                uint64_t tx_app_error_code, void *user_data,
                                void *stream_user_data) {
  int rv;

  rv = nghttp3_conn_resume_stream(conn, stream_id);
  if (rv != 0) {
    return NGHTTP3_ERR_CALLBACK_FAILURE;
  }

  return stream_close2(conn, flags, stream_id, rx_app_error_code,
                       tx_app_error_code, user_data, stream_user_data);
}

static int recv_wt_close_session(nghttp3_conn *conn, int64_t session_id,
                                 uint32_t wt_error_code, const uint8_t *msg,
                                 size_t msglen, void *user_data,
                                 void *stream_user_data) {
  userdata *ud = user_data;
  (void)conn;
  (void)stream_user_data;

  ++ud->recv_wt_close_session.ncalled;

  ud->recv_wt_close_session.session_id = session_id;
  ud->recv_wt_close_session.wt_error_code = wt_error_code;

  assert_size(sizeof(ud->recv_wt_close_session.error_msg), >=, msglen);

  if (msglen) {
    memcpy(ud->recv_wt_close_session.error_msg, msg, msglen);
  }

  ud->recv_wt_close_session.error_msglen = msglen;

  return 0;
}

typedef struct conn_options {
  const nghttp3_callbacks *callbacks;
  const nghttp3_settings *settings;
  int64_t control_stream_id;
  int64_t qenc_stream_id;
  int64_t qdec_stream_id;
  void *user_data;
} conn_options;

static void setup_conn_with_options(nghttp3_conn **pconn, int server,
                                    conn_options opts) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_callbacks callbacks;
  nghttp3_settings settings;
  int rv;

  if (opts.callbacks == NULL) {
    callbacks = (nghttp3_callbacks){0};
    opts.callbacks = &callbacks;
  }

  if (opts.settings == NULL) {
    nghttp3_settings_default(&settings);
    opts.settings = &settings;
  }

  if (server) {
    rv = nghttp3_conn_server_new(pconn, opts.callbacks, opts.settings, mem,
                                 opts.user_data);
  } else {
    rv = nghttp3_conn_client_new(pconn, opts.callbacks, opts.settings, mem,
                                 opts.user_data);
  }

  assert_int(0, ==, rv);

  rv = nghttp3_conn_bind_control_stream(*pconn, opts.control_stream_id);

  assert_int(0, ==, rv);
  assert_not_null((*pconn)->tx.ctrl);
  assert_uint64(NGHTTP3_STREAM_TYPE_CONTROL, ==, (*pconn)->tx.ctrl->type);

  rv = nghttp3_conn_bind_qpack_streams(*pconn, opts.qenc_stream_id,
                                       opts.qdec_stream_id);

  assert_int(0, ==, rv);
  assert_not_null((*pconn)->tx.qenc);
  assert_uint64(NGHTTP3_STREAM_TYPE_QPACK_ENCODER, ==, (*pconn)->tx.qenc->type);
  assert_not_null((*pconn)->tx.qdec);
  assert_uint64(NGHTTP3_STREAM_TYPE_QPACK_DECODER, ==, (*pconn)->tx.qdec->type);
}

static void setup_default_client_with_options(nghttp3_conn **pconn,
                                              conn_options opts) {
  if (opts.control_stream_id == 0) {
    opts.control_stream_id = 2;
  }

  if (opts.qenc_stream_id == 0) {
    opts.qenc_stream_id = 6;
  }

  if (opts.qdec_stream_id == 0) {
    opts.qdec_stream_id = 10;
  }

  setup_conn_with_options(pconn, 0, opts);
}

static void setup_default_client(nghttp3_conn **pconn) {
  conn_options opts = {0};

  setup_default_client_with_options(pconn, opts);
}

static void setup_default_server_with_options(nghttp3_conn **pconn,
                                              conn_options opts) {
  if (opts.control_stream_id == 0) {
    opts.control_stream_id = 3;
  }

  if (opts.qenc_stream_id == 0) {
    opts.qenc_stream_id = 7;
  }

  if (opts.qdec_stream_id == 0) {
    opts.qdec_stream_id = 11;
  }

  setup_conn_with_options(pconn, 1, opts);
}

static void setup_default_server(nghttp3_conn **pconn) {
  conn_options opts = {0};

  setup_default_server_with_options(pconn, opts);
}

static void conn_finish_write(nghttp3_conn *conn, const nghttp3_vec *vec,
                              size_t veccnt) {
  size_t len;
  int rv;

  len = (size_t)nghttp3_vec_len(vec, veccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);
}

static void conn_write_initial_streams(nghttp3_conn *conn) {
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  size_t len;
  int fin;
  int rv;

  /* control stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(conn->tx.ctrl->node.id, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, stream_id, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

  assert_int(0, ==, rv);
  assert_uint64(len, ==, conn->tx.ctrl->ack_offset);

  /* QPACK decoder stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(conn->tx.qdec->node.id, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, stream_id, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

  assert_int(0, ==, rv);
  assert_uint64(len, ==, conn->tx.qdec->ack_offset);

  /* QPACK encoder stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(conn->tx.qenc->node.id, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, stream_id, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

  assert_int(0, ==, rv);
  assert_uint64(len, ==, conn->tx.qenc->ack_offset);

  /* Assert that client does not write more. */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
}

static void conn_read_control_stream(nghttp3_conn *conn, int64_t stream_id,
                                     const nghttp3_frame *fr) {
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, fr);

  nconsumed = nghttp3_conn_read_stream2(
    conn, stream_id, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
}

void test_nghttp3_conn_read_control(void) {
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .recv_settings2 = recv_settings2,
    .rand = rand_cb,
  };
  static const nghttp3_callbacks deprecated_callbacks = {
    .recv_settings = recv_settings,
    .rand = rand_cb,
  };
  uint8_t rawbuf[2048];
  nghttp3_buf buf;
  nghttp3_settings_entry ents[16];
  nghttp3_frame fr;
  nghttp3_ssize nconsumed;
  size_t i;
  nghttp3_stream *stream;
  userdata ud;
  conn_options opts;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 4,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE,
    .value = 65536,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = 1000000009,
    .value = 1000000007,
  };
  ents[2] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 4096,
  };
  ents[3] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 99,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  ud = (userdata){0};
  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_uint64(65536, ==, conn->remote.settings.max_field_section_size);
  assert_size(4096, ==, conn->remote.settings.qpack_max_dtable_capacity);
  assert_size(99, ==, conn->remote.settings.qpack_blocked_streams);
  assert_size(4096, ==, conn->qenc.ctx.hard_max_dtable_capacity);
  assert_size(4096, ==, conn->qenc.ctx.max_dtable_capacity);
  assert_size(4096, ==, conn->qenc.decoder_max_dtable_capacity);
  assert_size(99, ==, conn->qenc.ctx.max_blocked_streams);
  assert_size(1, ==, ud.recv_settings2_cb.ncalled);
  assert_uint64(65536, ==,
                ud.recv_settings2_cb.settings.max_field_section_size);
  assert_size(4096, ==,
              ud.recv_settings2_cb.settings.qpack_max_dtable_capacity);
  assert_size(99, ==, ud.recv_settings2_cb.settings.qpack_blocked_streams);

  nghttp3_conn_del(conn);

  /* Feed 1 byte at a time to verify that state machine works */
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
    nconsumed =
      nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1, /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  assert_uint64(65536, ==, conn->remote.settings.max_field_section_size);
  assert_size(4096, ==, conn->remote.settings.qpack_max_dtable_capacity);
  assert_size(99, ==, conn->remote.settings.qpack_blocked_streams);

  nghttp3_conn_del(conn);

  /* Receive empty SETTINGS */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  ud = (userdata){0};
  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(1, ==, ud.recv_settings2_cb.ncalled);
  assert_uint64(NGHTTP3_VARINT_MAX, ==,
                ud.recv_settings2_cb.settings.max_field_section_size);
  assert_size(0, ==, ud.recv_settings2_cb.settings.qpack_max_dtable_capacity);
  assert_size(0, ==, ud.recv_settings2_cb.settings.qpack_blocked_streams);

  nghttp3_conn_del(conn);

  /* Receiver should enforce its own limits for QPACK parameters. */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 4097,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 101,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(4097, ==, conn->remote.settings.qpack_max_dtable_capacity);
  assert_size(101, ==, conn->remote.settings.qpack_blocked_streams);
  assert_size(4096, ==, conn->qenc.ctx.hard_max_dtable_capacity);
  assert_size(4096, ==, conn->qenc.ctx.max_dtable_capacity);
  assert_size(4097, ==, conn->qenc.decoder_max_dtable_capacity);
  assert_size(100, ==, conn->qenc.ctx.max_blocked_streams);

  nghttp3_conn_del(conn);

  /* Receiving multiple nonzero SETTINGS_QPACK_MAX_TABLE_CAPACITY is
     treated as error. */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 4097,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 4097,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_SETTINGS_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving multiple nonzero SETTINGS_QPACK_BLOCKED_STREAMS is
     treated as error. */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 1,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 1,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_SETTINGS_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive ENABLE_CONNECT_PROTOCOL = 1 */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
    .value = 1,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_uint8(1, ==, conn->remote.settings.enable_connect_protocol);

  nghttp3_conn_del(conn);

  /* Receiving ENABLE_CONNECT_PROTOCOL = 0 after seeing
     ENABLE_CONNECT_PROTOCOL = 1 */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
    .value = 1,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_SETTINGS_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive H3_DATAGRAM = 1 */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
    .value = 1,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_uint8(1, ==, conn->remote.settings.h3_datagram);

  nghttp3_conn_del(conn);

  /* Receive H3_DATAGRAM = 0 */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_uint8(0, ==, conn->remote.settings.h3_datagram);

  nghttp3_conn_del(conn);

  /* Receive H3_DATAGRAM which is neither 0 nor 1 */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
    .value = 2,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_SETTINGS_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive SETTINGS in 1 byte at a time */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
    .value = 1,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE,
    .value = 4096,
  };

  nghttp3_write_frame(&buf, &fr);

  setup_default_server(&conn);

  for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Receive SETTINGS in 2 calls */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 2,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
    .value = 1,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE,
    .value = 4096,
  };

  nghttp3_write_frame(&buf, &fr);

  for (i = 1; i < nghttp3_buf_len(&buf) - 1; ++i) {
    setup_default_server_with_options(&conn, opts);

    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, i,
                                          /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)i, ==, nconsumed);

    nconsumed =
      nghttp3_conn_read_stream2(conn, 2, buf.pos + i, nghttp3_buf_len(&buf) - i,
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&buf) - i), ==, nconsumed);

    stream = nghttp3_conn_find_stream(conn, 2);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);
  }

  /* Receive SETTINGS frame that lacks value */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_SETTINGS);
  buf.last = nghttp3_put_uvarint(
    buf.last,
    nghttp3_put_uvarintlen(NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL));
  buf.last =
    nghttp3_put_uvarint(buf.last, NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL);

  setup_default_server(&conn);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive SETTINGS frame that lacks value in 2 calls */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_SETTINGS);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(0xFFFF));
  buf.last = nghttp3_put_uvarint(buf.last, 0xFFFF);

  setup_default_server(&conn);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf) - 1,
                              /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&buf) - 1), ==, nconsumed);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos + nghttp3_buf_len(&buf) - 1, 1,
                              /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive a frame other than SETTINGS as a first frame */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  /* unknown frame */
  buf.last = nghttp3_put_uvarint(buf.last, 1000000007);
  /* and its length */
  buf.last = nghttp3_put_uvarint(buf.last, 1000000009);

  setup_default_server(&conn);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_MISSING_SETTINGS, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive SETTINGS frame more than once */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);
  nghttp3_write_frame(&buf, &fr);

  setup_default_server(&conn);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive an unknown frame */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  /* unknown frame */
  buf.last = nghttp3_put_uvarint(buf.last, 1000000007);
  /* and its length */
  buf.last = nghttp3_put_uvarint(buf.last, 100);

  setup_default_server(&conn);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_IGN_FRAME, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Receiving too many unknown frames */
  nghttp3_buf_reset(&buf);

  setup_default_server(&conn);

  conn_read_control_stream(conn, 2, &fr);

  /* unknown frame */
  buf.last = nghttp3_put_uvarint(buf.last, 1000000007);
  /* and its length */
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nconsumed = nghttp3_conn_read_stream2(
      conn, 2, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Deprecated recv_settings */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 5,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE,
    .value = 178,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 39,
  };
  ents[2] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 787,
  };
  ents[3] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
    .value = 1,
  };
  ents[4] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
    .value = 1,
  };

  nghttp3_write_frame(&buf, &fr);

  opts = (conn_options){
    .callbacks = &deprecated_callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  ud = (userdata){0};
  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_uint64(178, ==, conn->remote.settings.max_field_section_size);
  assert_size(39, ==, conn->remote.settings.qpack_max_dtable_capacity);
  assert_size(787, ==, conn->remote.settings.qpack_blocked_streams);
  assert_uint8(1, ==, conn->remote.settings.enable_connect_protocol);
  assert_uint8(1, ==, conn->remote.settings.h3_datagram);
  assert_size(1, ==, ud.recv_settings_cb.ncalled);
  assert_uint64(178, ==, ud.recv_settings_cb.settings.max_field_section_size);
  assert_size(39, ==, ud.recv_settings_cb.settings.qpack_max_dtable_capacity);
  assert_size(787, ==, ud.recv_settings_cb.settings.qpack_blocked_streams);
  assert_uint8(1, ==, ud.recv_settings_cb.settings.enable_connect_protocol);
  assert_uint8(1, ==, ud.recv_settings_cb.settings.h3_datagram);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_write_control(void) {
  nghttp3_conn *conn;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  int fin;
  nghttp3_settings settings;
  conn_options opts;
  nghttp3_ssize nread;
  nghttp3_settings_entry ents[16];
  nghttp3_frame fr;

  setup_default_server(&conn);

  assert_not_null(conn->tx.ctrl);
  assert_uint64(NGHTTP3_STREAM_TYPE_CONTROL, ==, conn->tx.ctrl->type);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(3, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_size(1, <, vec[0].len);
  assert_uint8(NGHTTP3_STREAM_TYPE_CONTROL, ==, vec[0].base[0]);

  nghttp3_conn_del(conn);

  /* Enable H3 DATAGRAM and CONNECT protocol */
  nghttp3_settings_default(&settings);
  settings.h3_datagram = 1;
  settings.enable_connect_protocol = 1;

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(3, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_size(1, <, vec[0].len);
  assert_uint8(NGHTTP3_STREAM_TYPE_CONTROL, ==, vec[0].base[0]);

  ++vec[0].base;
  --vec[0].len;

  fr.settings.iv = ents;
  nread = nghttp3_decode_settings_frame(&fr.settings, vec, 1);

  assert_ptrdiff((nghttp3_ssize)vec[0].len, ==, nread);
  assert_size(5, ==, fr.settings.niv);

  assert_uint64(NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE, ==,
                fr.settings.iv[0].id);
  assert_uint64(NGHTTP3_VARINT_MAX, ==, fr.settings.iv[0].value);

  assert_uint64(NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY, ==,
                fr.settings.iv[1].id);
  assert_uint64(0, ==, fr.settings.iv[1].value);

  assert_uint64(NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS, ==,
                fr.settings.iv[2].id);
  assert_uint64(0, ==, fr.settings.iv[2].value);

  assert_uint64(NGHTTP3_SETTINGS_ID_H3_DATAGRAM, ==, fr.settings.iv[3].id);
  assert_uint64(1, ==, fr.settings.iv[3].value);

  assert_uint64(NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL, ==,
                fr.settings.iv[4].id);
  assert_uint64(1, ==, fr.settings.iv[4].value);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_submit_request(void) {
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .acked_stream_data = acked_stream_data,
  };
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int rv;
  int64_t stream_id;
  static const nghttp3_nv large_nva[] = {
    MAKE_NV(":path", "/alpha/bravo/charlie/delta/echo/foxtrot/golf/hotel"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV("priority", "u=0,i"),
    MAKE_NV("user-agent",
            "alpha=bravo; charlie=delta; echo=foxtrot; golf=hotel; "
            "india=juliett; kilo=lima; mike=november; oscar=papa; "
            "quebec=romeo; sierra=tango; uniform=vector; whiskey=xray; "
            "yankee=zulu"),
  };
  static const nghttp3_nv trailer_nva[] = {
    MAKE_NV("digest", "foo"),
  };
  uint64_t len;
  size_t i;
  nghttp3_stream *stream;
  userdata ud = {0};
  nghttp3_data_reader dr;
  nghttp3_settings_entry ents[16];
  nghttp3_frame fr;
  nghttp3_typed_buf *tbuf;
  int fin;
  size_t outq_idx;
  conn_options opts;

  ud.data.left = 2000;
  ud.data.step = 1200;

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  dr.read_data = step_read_data;
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  /* This will write control stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(2, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_uint64(0, <, nghttp3_vec_len(vec, (size_t)sveccnt));
  assert_size(1, ==, nghttp3_ringbuf_len(&conn->tx.qdec->outq));
  assert_size(0, ==, conn->tx.ctrl->outq_idx);

  tbuf = nghttp3_ringbuf_get(&conn->tx.ctrl->outq, 0);

  assert_size(0, ==, nghttp3_buf_offset(&tbuf->buf));

  rv = nghttp3_conn_add_write_offset(conn, 2, vec[0].len);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_ringbuf_len(&conn->tx.ctrl->outq));
  assert_size(1, ==, conn->tx.ctrl->outq_idx);

  rv = nghttp3_conn_add_ack_offset(conn, 2, vec[0].len);

  assert_int(0, ==, rv);
  assert_size(0, ==, nghttp3_ringbuf_len(&conn->tx.ctrl->outq));
  assert_size(0, ==, conn->tx.ctrl->outq_idx);
  assert_uint64(vec[0].len, ==, conn->tx.ctrl->ack_offset);

  /* This will write QPACK decoder stream; just stream type */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(10, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_uint64(1, ==, nghttp3_vec_len(vec, (size_t)sveccnt));
  assert_size(1, ==, nghttp3_ringbuf_len(&conn->tx.qdec->outq));
  assert_size(0, ==, conn->tx.qdec->outq_idx);

  tbuf = nghttp3_ringbuf_get(&conn->tx.qdec->outq, 0);

  assert_size(0, ==, nghttp3_buf_offset(&tbuf->buf));

  /* Calling twice will return the same result */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(10, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, 10, vec[0].len);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_ringbuf_len(&conn->tx.qdec->outq));
  assert_size(1, ==, conn->tx.qdec->outq_idx);

  tbuf = nghttp3_ringbuf_get(&conn->tx.qdec->outq, 0);

  assert_size(vec[0].len, ==, nghttp3_buf_offset(&tbuf->buf));

  rv = nghttp3_conn_add_ack_offset(conn, 10, vec[0].len);

  assert_int(0, ==, rv);
  assert_size(0, ==, nghttp3_ringbuf_len(&conn->tx.qdec->outq));
  assert_size(0, ==, conn->tx.qdec->outq_idx);
  assert_uint64(1, ==, conn->tx.qdec->ack_offset);

  /* This will write QPACK encoder stream; just stream type */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(6, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, 6, vec[0].len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 6, vec[0].len);

  assert_int(0, ==, rv);

  /* This will write request stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);
  assert_false(nghttp3_conn_is_stream_flushed(conn, stream_id));

  len = nghttp3_vec_len(vec, (size_t)sveccnt);
  for (i = 0; i < len; ++i) {
    rv = nghttp3_conn_add_write_offset(conn, 0, 1);

    assert_int(0, ==, rv);

    if (i == len - 1) {
      assert_true(nghttp3_conn_is_stream_flushed(conn, stream_id));
    } else {
      assert_false(nghttp3_conn_is_stream_flushed(conn, stream_id));
    }

    rv = nghttp3_conn_add_ack_offset(conn, 0, 1);

    assert_int(0, ==, rv);
  }

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);

  len = nghttp3_vec_len(vec, (size_t)sveccnt);

  for (i = 0; i < len; ++i) {
    rv = nghttp3_conn_add_write_offset(conn, 0, 1);

    assert_int(0, ==, rv);

    if (i == len - 1) {
      assert_true(nghttp3_conn_is_stream_flushed(conn, stream_id));
    } else {
      assert_false(nghttp3_conn_is_stream_flushed(conn, stream_id));
    }

    rv = nghttp3_conn_add_ack_offset(conn, 0, 1);

    assert_int(0, ==, rv);
  }

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_size(0, ==, nghttp3_ringbuf_len(&stream->outq));
  assert_size(0, ==, nghttp3_ringbuf_len(&stream->chunks));
  assert_size(0, ==, stream->outq_idx);
  assert_uint64(2023, ==, stream->ack_offset);
  assert_uint64(2000, ==, ud.ack.acc);

  nghttp3_conn_del(conn);

  /* QPACK request buffer exceeds NGHTTP3_STREAM_MAX_COPY_THRES */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, large_nva,
                                   nghttp3_arraylen(large_nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  /* Extra vector */
  assert_ptrdiff(2, ==, sveccnt);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id,
                                   nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);

  /* QPACK encoder buffer exceeds NGHTTP3_STREAM_MAX_COPY_THRES */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 4096,
  };

  conn_read_control_stream(conn, 3, &fr);

  rv = nghttp3_conn_submit_request(conn, 0, large_nva,
                                   nghttp3_arraylen(large_nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(conn->tx.qenc->node.id, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  tbuf = nghttp3_ringbuf_get(&conn->tx.qenc->outq,
                             nghttp3_ringbuf_len(&conn->tx.qenc->outq) - 1);

  assert_enum(nghttp3_buf_type, NGHTTP3_BUF_TYPE_PRIVATE, ==, tbuf->type);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id,
                                   nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);

  /* Extend the last shared buffer after it is written out */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  dr.read_data = empty_read_data;
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, stream_id);
  outq_idx = stream->outq_idx;

  rv = nghttp3_conn_submit_trailers(conn, 0, trailer_nva,
                                    nghttp3_arraylen(trailer_nva));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_size(outq_idx - 1, ==, stream->outq_idx);

  nghttp3_conn_del(conn);

  /* Make sure that just sending fin works. */
  opts = (conn_options){
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  dr.read_data = block_then_step_read_data;
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  ud.data.nblock = 1;
  ud.data.left = 0;
  ud.data.step = 0;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_false(fin);

  len = nghttp3_vec_len(vec, (size_t)sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, stream_id, (size_t)len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_resume_stream(conn, stream_id);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(0, ==, sveccnt);
  assert_true(fin);

  /* This should not acknowledge fin which has not yet been handed out
     to network. */
  rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(0, ==, sveccnt);
  assert_true(fin);

  rv = nghttp3_conn_add_write_offset(conn, stream_id, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(-1, ==, stream_id);
  assert_ptrdiff(0, ==, sveccnt);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id, 0);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);

  /* Client-side scheduling with priority */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &(nghttp3_data_reader){
                                     .read_data = stream_step_read_data,
                                   },
                                   &(step_reader){
                                     .left = 16 * 1024,
                                     .step = 4096,
                                   });

  assert_int(0, ==, rv);

  rv = nghttp3_conn_submit_request(conn, 4, req_nva, nghttp3_arraylen(req_nva),
                                   &(nghttp3_data_reader){
                                     .read_data = stream_step_read_data,
                                   },
                                   &(step_reader){
                                     .left = 16 * 1024,
                                     .step = 4096,
                                   });

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(4, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_http_request(void) {
  nghttp3_conn *cl, *sv;
  static const nghttp3_callbacks callbacks = {
    .begin_headers = begin_headers,
    .recv_header = recv_header,
    .end_headers = end_headers,
  };
  nghttp3_settings settings;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  nghttp3_ssize sconsumed;
  int rv;
  int64_t stream_id;
  static const nghttp3_nv respnva[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("server", "nghttp3"),
    MAKE_NV("content-length", "1999"),
  };
  nghttp3_data_reader dr;
  int fin;
  userdata clud = {0}, svud = {0};
  size_t i;
  size_t nconsumed;
  size_t nread;
  conn_options opts;

  nghttp3_settings_default(&settings);

  settings.qpack_max_dtable_capacity = 4096;
  settings.qpack_blocked_streams = 100;

  clud.data.left = 2000;
  clud.data.step = 1200;

  svud.data.left = 1999;
  svud.data.step = 1000;

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
  };

  opts.user_data = &clud;

  setup_default_client_with_options(&cl, opts);

  opts.user_data = &svud;

  setup_default_server_with_options(&sv, opts);

  dr.read_data = step_read_data;
  rv = nghttp3_conn_submit_request(cl, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  nread = 0;
  nconsumed = 0;

  for (;;) {
    sveccnt = nghttp3_conn_writev_stream(cl, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    assert_ptrdiff(0, <=, sveccnt);

    if (sveccnt <= 0) {
      break;
    }

    rv = nghttp3_conn_add_write_offset(
      cl, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

    assert_int(0, ==, rv);

    for (i = 0; i < (size_t)sveccnt; ++i) {
      sconsumed =
        nghttp3_conn_read_stream2(sv, stream_id, vec[i].base, vec[i].len,
                                  fin && i == (size_t)sveccnt - 1, 0);
      assert_ptrdiff(0, <=, sconsumed);

      nread += vec[i].len;
      nconsumed += (size_t)sconsumed;
    }

    rv = nghttp3_conn_add_ack_offset(cl, stream_id,
                                     nghttp3_vec_len(vec, (size_t)sveccnt));

    assert_int(0, ==, rv);
  }

  assert_size(nread, ==, nconsumed + 2000);

  rv = nghttp3_conn_submit_response(sv, 0, respnva, nghttp3_arraylen(respnva),
                                    &dr);

  assert_int(0, ==, rv);

  nread = 0;
  nconsumed = 0;

  for (;;) {
    sveccnt = nghttp3_conn_writev_stream(sv, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    assert_ptrdiff(0, <=, sveccnt);

    if (sveccnt <= 0) {
      break;
    }

    rv = nghttp3_conn_add_write_offset(
      sv, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

    assert_int(0, ==, rv);

    for (i = 0; i < (size_t)sveccnt; ++i) {
      sconsumed =
        nghttp3_conn_read_stream2(cl, stream_id, vec[i].base, vec[i].len,
                                  fin && i == (size_t)sveccnt - 1, 0);
      assert_ptrdiff(0, <=, sconsumed);

      nread += vec[i].len;
      nconsumed += (size_t)sconsumed;
    }

    rv = nghttp3_conn_add_ack_offset(sv, stream_id,
                                     nghttp3_vec_len(vec, (size_t)sveccnt));

    assert_int(0, ==, rv);
  }

  assert_size(nread, ==, nconsumed + 1999);

  nghttp3_conn_del(sv);
  nghttp3_conn_del(cl);
}

typedef struct check_http_header_opts {
  int connect_method;
} check_http_header_opts;

static void check_http_header(const nghttp3_nv *nva, size_t nvlen, int request,
                              int want_lib_error,
                              check_http_header_opts check_opts) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  nghttp3_settings settings;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  nghttp3_stream *stream;
  conn_options opts;

  nghttp3_settings_default(&settings);
  settings.enable_connect_protocol = 1;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nvlen,
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  opts = (conn_options){
    .settings = &settings,
  };

  if (request) {
    setup_default_server_with_options(&conn, opts);
    nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  } else {
    setup_default_client_with_options(&conn, opts);
    nghttp3_conn_create_stream(conn, &stream, 0);
    stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

    if (check_opts.connect_method) {
      stream->rx.http.flags |= NGHTTP3_HTTP_FLAG_METH_CONNECT;
    }
  }

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  if (want_lib_error) {
    assert_ptrdiff(want_lib_error, ==, sconsumed);
  } else {
    assert_ptrdiff(0, <, sconsumed);
  }

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

static void check_http_resp_header(const nghttp3_nv *nva, size_t nvlen,
                                   int want_lib_error) {
  check_http_header(nva, nvlen, /* request = */ 0, want_lib_error,
                    (check_http_header_opts){0});
}

static void check_http_resp_header_with_options(const nghttp3_nv *nva,
                                                size_t nvlen,
                                                int want_lib_error,
                                                check_http_header_opts opts) {
  check_http_header(nva, nvlen, /* request = */ 0, want_lib_error, opts);
}

static void check_http_req_header(const nghttp3_nv *nva, size_t nvlen,
                                  int want_lib_error) {
  check_http_header(nva, nvlen, /* request = */ 1, want_lib_error,
                    (check_http_header_opts){0});
}

void test_nghttp3_conn_http_resp_header(void) {
  /* test case for response */
  /* response header lacks :status */
  static const nghttp3_nv nostatus_resnv[] = {
    MAKE_NV("server", "foo"),
  };
  /* response header has 2 :status */
  static const nghttp3_nv dupstatus_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV(":status", "200"),
  };
  /* response header has bad pseudo header :scheme */
  static const nghttp3_nv badpseudo_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV(":scheme", "https"),
  };
  /* response header has :status after regular header field */
  static const nghttp3_nv latepseudo_resnv[] = {
    MAKE_NV("server", "foo"),
    MAKE_NV(":status", "200"),
  };
  /* response header has bad status code */
  static const nghttp3_nv badstatus_resnv[] = {
    MAKE_NV(":status", "2000"),
  };
  /* response header has bad content-length */
  static const nghttp3_nv badcl_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("content-length", "-1"),
  };
  /* response header has multiple content-length */
  static const nghttp3_nv dupcl_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("content-length", "0"),
    MAKE_NV("content-length", "0"),
  };
  /* response header has disallowed header field */
  static const nghttp3_nv badhd_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("connection", "close"),
  };
  /* response header has content-length with 100 status code */
  static const nghttp3_nv cl1xx_resnv[] = {
    MAKE_NV(":status", "100"),
    MAKE_NV("content-length", "0"),
  };
  /* response header has 0 content-length with 204 status code */
  static const nghttp3_nv cl204_resnv[] = {
    MAKE_NV(":status", "204"),
    MAKE_NV("content-length", "0"),
  };
  /* response header has nonzero content-length with 204 status
     code */
  static const nghttp3_nv clnonzero204_resnv[] = {
    MAKE_NV(":status", "204"),
    MAKE_NV("content-length", "100"),
  };
  /* status code 101 should not be used in HTTP/3 because it is used
     for HTTP Upgrade which HTTP/3 removes. */
  static const nghttp3_nv status101_resnv[] = {
    MAKE_NV(":status", "101"),
  };
  /* response header has te header field that contains invalid
     value. */
  static const nghttp3_nv invalidte_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("te", "trailer2"),
  };
  /* response header has te header field that contains TRAiLERS. */
  static const nghttp3_nv te_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("te", "TRAiLERS"),
  };
  /* response header has a bad header value. */
  static const nghttp3_nv badvalue_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("foo", "\x7F"),
  };
  /* response header has empty header name followed by a pseudo
     header. */
  static const nghttp3_nv emptynamepseudo_resnv[] = {
    MAKE_NV("", "foo"),
    MAKE_NV(":status", "200"),
  };
  /* response header contains a upper-cased header name. */
  static const nghttp3_nv upcasename_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("Cookie", "foo=bar"),
  };
  /* response header contains a name that contains upper-cased char
     after invalid char. */
  static const nghttp3_nv upcasenameafterbadchar_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("cookie A", "foo=bar"),
  };
  /* response header contains status code that includes the leading
     zero. */
  static const nghttp3_nv lzstatus_resnv[] = {
    MAKE_NV(":status", "022"),
  };
  /* response header contains status code that consists of 2
     digits. */
  static const nghttp3_nv twodigstatus_resnv[] = {
    MAKE_NV(":status", "20"),
  };

  check_http_resp_header(nostatus_resnv, nghttp3_arraylen(nostatus_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(dupstatus_resnv, nghttp3_arraylen(dupstatus_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(badpseudo_resnv, nghttp3_arraylen(badpseudo_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(latepseudo_resnv, nghttp3_arraylen(latepseudo_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(badstatus_resnv, nghttp3_arraylen(badstatus_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(badcl_resnv, nghttp3_arraylen(badcl_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(dupcl_resnv, nghttp3_arraylen(dupcl_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(badhd_resnv, nghttp3_arraylen(badhd_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  /* Ignore content-length in 1xx response. */
  check_http_resp_header(cl1xx_resnv, nghttp3_arraylen(cl1xx_resnv), 0);
  /* This is allowed to work with widely used services. */
  check_http_resp_header(cl204_resnv, nghttp3_arraylen(cl204_resnv), 0);
  check_http_resp_header(clnonzero204_resnv,
                         nghttp3_arraylen(clnonzero204_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header_with_options(clnonzero204_resnv,
                                      nghttp3_arraylen(clnonzero204_resnv), 0,
                                      (check_http_header_opts){
                                        .connect_method = 1,
                                      });
  check_http_resp_header(status101_resnv, nghttp3_arraylen(status101_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(invalidte_resnv, nghttp3_arraylen(invalidte_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(te_resnv, nghttp3_arraylen(te_resnv), 0);
  check_http_resp_header(badvalue_resnv, nghttp3_arraylen(badvalue_resnv), 0);
  check_http_resp_header(emptynamepseudo_resnv,
                         nghttp3_arraylen(emptynamepseudo_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(upcasename_resnv, nghttp3_arraylen(upcasename_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(upcasenameafterbadchar_resnv,
                         nghttp3_arraylen(upcasenameafterbadchar_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(lzstatus_resnv, nghttp3_arraylen(lzstatus_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_resp_header(twodigstatus_resnv,
                         nghttp3_arraylen(twodigstatus_resnv),
                         NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
}

void test_nghttp3_conn_http_req_header(void) {
  /* test case for request */
  /* request header has no :path */
  static const nghttp3_nv nopath_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* request header has CONNECT method, but followed by :path */
  static const nghttp3_nv earlyconnect_reqnv[] = {
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":authority", "localhost"),
  };
  /* request header has CONNECT method following :path */
  static const nghttp3_nv lateconnect_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost"),
  };
  /* request header has multiple :path */
  static const nghttp3_nv duppath_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":path", "/"),
  };
  /* request header has bad content-length */
  static const nghttp3_nv badcl_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("content-length", "-1"),
  };
  /* request header has multiple content-length */
  static const nghttp3_nv dupcl_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("content-length", "0"),     MAKE_NV("content-length", "0"),
  };
  /* request header has content-length that is empty string */
  static const nghttp3_nv emptycl_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("content-length", ""),
  };
  /* request header has content-length that is greater than
     NGHTTP3_MAX_VARINT */
  static const nghttp3_nv toolargecl_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":path", "/"),
    MAKE_NV("content-length", "4611686018427387904"),
  };
  /* request header has content-length that is much greater than
     NGHTTP3_MAX_VARINT */
  static const nghttp3_nv fartoolargecl_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":path", "/"),
    MAKE_NV("content-length", "5611686018427387904"),
  };
  /* request header has content-length that is equal to
     NGHTTP3_MAX_VARINT */
  static const nghttp3_nv largestcl_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "POST"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":path", "/"),
    MAKE_NV("content-length", "4611686018427387903"),
  };
  /* request header has disallowed header field */
  static const nghttp3_nv badhd_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("connection", "close"),
  };
  /* request header has :authority header field containing illegal
     characters */
  static const nghttp3_nv badauthority_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "\x0D\x0Alocalhost"),
    MAKE_NV(":path", "/"),
  };
  /* request header has regular header field containing illegal
     character before all mandatory header fields are seen. */
  static const nghttp3_nv badhdbtw_reqnv[] = {
    MAKE_NV(":scheme", "https"), MAKE_NV(":method", "GET"),
    MAKE_NV("foo", "\x0D\x0A"),  MAKE_NV(":authority", "localhost"),
    MAKE_NV(":path", "/"),
  };
  /* request header has "*" in :path header field while method is GET.
     :path is received before :method */
  static const nghttp3_nv asteriskget1_reqnv[] = {
    MAKE_NV(":path", "*"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "GET"),
  };
  /* request header has "*" in :path header field while method is GET.
     :method is received before :path */
  static const nghttp3_nv asteriskget2_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":path", "*"),
  };
  /* OPTIONS method can include "*" in :path header field.  :path is
     received before :method. */
  static const nghttp3_nv asteriskoptions1_reqnv[] = {
    MAKE_NV(":path", "*"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "OPTIONS"),
  };
  /* OPTIONS method can include "*" in :path header field.  :method is
     received before :path. */
  static const nghttp3_nv asteriskoptions2_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "OPTIONS"),
    MAKE_NV(":path", "*"),
  };
  /* header name contains invalid character */
  static const nghttp3_nv invalidname_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("\x0Foo", "zzz"),
  };
  /* header value contains invalid character */
  static const nghttp3_nv invalidvalue_reqnv[] = {
    MAKE_NV(":scheme", "https"),        MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"), MAKE_NV(":path", "/"),
    MAKE_NV("foo", "\x0zzz"),
  };
  /* :protocol is not allowed unless it is enabled by the local
     endpoint. */
  /* :protocol is allowed if SETTINGS_CONNECT_PROTOCOL is enabled by
     the local endpoint. */
  static const nghttp3_nv connectproto_reqnv[] = {
    MAKE_NV(":scheme", "https"),       MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),     MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket"),
  };
  /* :protocol is only allowed with CONNECT method. */
  static const nghttp3_nv connectprotoget_reqnv[] = {
    MAKE_NV(":scheme", "https"),       MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),         MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket"),
  };
  /* CONNECT method with :protocol requires :path. */
  static const nghttp3_nv connectprotonopath_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket"),
  };
  /* CONNECT method with :protocol requires :authority. */
  static const nghttp3_nv connectprotonoauth_reqnv[] = {
    MAKE_NV(":scheme", "http"),        MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),     MAKE_NV("host", "localhost"),
    MAKE_NV(":protocol", "websocket"),
  };
  /* regular CONNECT method should succeed with
     SETTINGS_CONNECT_PROTOCOL */
  static const nghttp3_nv regularconnect_reqnv[] = {
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost"),
  };
  /* scheme is an empty string. */
  static const nghttp3_nv emptyscheme_reqnv[] = {
    MAKE_NV(":scheme", ""),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* scheme contains a string that starts with a character that is not
     in [a-zA-Z]. */
  static const nghttp3_nv badprefixscheme_reqnv[] = {
    MAKE_NV(":scheme", "@"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* scheme contains a bad character. */
  static const nghttp3_nv badcharscheme_reqnv[] = {
    MAKE_NV(":scheme", "http*"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* scheme contains all allowed characters. */
  static const nghttp3_nv allcharscheme_reqnv[] = {
    MAKE_NV(
      ":scheme",
      "aabcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+-."),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* method is an empty string. */
  static const nghttp3_nv emptymethod_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", ""),
    MAKE_NV(":authority", "localhost"),
  };
  /* method contains a bad character. */
  static const nghttp3_nv badcharmethod_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET\xB2"),
    MAKE_NV(":authority", "localhost"),
  };
  /* empty :path for https URI. */
  static const nghttp3_nv emptyhttpspath_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", ""),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* empty :path for http URI. */
  static const nghttp3_nv emptyhttppath_reqnv[] = {
    MAKE_NV(":scheme", "http"),
    MAKE_NV(":path", ""),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* empty :path for non-https/http URI. */
  static const nghttp3_nv emptypath_reqnv[] = {
    MAKE_NV(":scheme", "something"),
    MAKE_NV(":path", ""),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* :path contains a bad character. */
  static const nghttp3_nv badcharpath_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/\x01"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  /* HEAD method is used. */
  static const nghttp3_nv headmethod_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "HEAD"),
    MAKE_NV(":authority", "localhost"),
  };
  /* :protocol is given twice. */
  static const nghttp3_nv dupproto_reqnv[] = {
    MAKE_NV(":scheme", "https"),       MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),     MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket"), MAKE_NV(":protocol", "websocket"),
  };
  /* :protocol is an empty string. */
  static const nghttp3_nv emptyproto_reqnv[] = {
    MAKE_NV(":scheme", "https"),   MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"), MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", ""),
  };
  /* :protocol contains a list of tokens. */
  static const nghttp3_nv listproto_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket, h2c"),
  };
  /* :protocol contains a bad character. */
  static const nghttp3_nv badcharproto_reqnv[] = {
    MAKE_NV(":scheme", "https"),           MAKE_NV(":path", "/"),
    MAKE_NV(":method", "CONNECT"),         MAKE_NV(":authority", "localhost"),
    MAKE_NV(":protocol", "websocket\x99"),
  };
  /* host contains a bad character. */
  static const nghttp3_nv badcharhost_reqnv[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "HEAD"),
    MAKE_NV("host", "localhost\x99"),
  };
  /* host is given twice. */
  static const nghttp3_nv duphost_reqnv[] = {
    MAKE_NV(":scheme", "https"),  MAKE_NV(":path", "/"),
    MAKE_NV(":method", "HEAD"),   MAKE_NV("host", "localhost"),
    MAKE_NV("host", "localhost"),
  };
  /* request header has te header field that contains invalid
     value. */
  static const nghttp3_nv invalidte_reqnv[] = {
    MAKE_NV(":scheme", "https"), MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),   MAKE_NV(":authority", "localhost"),
    MAKE_NV("te", "trailer2"),
  };
  /* request header has te header field that contains TRAiLERS. */
  static const nghttp3_nv te_reqnv[] = {
    MAKE_NV(":scheme", "https"), MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),   MAKE_NV(":authority", "localhost"),
    MAKE_NV("te", "TRAiLERS"),
  };
  /* priority header has a bad character. */
  static const nghttp3_nv badcharpriority_reqnv[] = {
    MAKE_NV(":scheme", "https"), MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),   MAKE_NV(":authority", "localhost"),
    MAKE_NV("priority", "\x7F"),
  };
  /* priority header is followed by bad priority header. */
  static const nghttp3_nv dupbadcharpriority_reqnv[] = {
    MAKE_NV(":scheme", "https"), MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),   MAKE_NV(":authority", "localhost"),
    MAKE_NV("priority", "\x7F"), MAKE_NV("priority", "i"),
  };
  /* request header has :status header. */
  static const nghttp3_nv unknownpseudohd_reqnv[] = {
    MAKE_NV(":scheme", "https"),     MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),       MAKE_NV(":authority", "localhost"),
    MAKE_NV(":status", "localhost"),
  };

  /* request header has no :path */
  check_http_req_header(nopath_reqnv, nghttp3_arraylen(nopath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(earlyconnect_reqnv,
                        nghttp3_arraylen(earlyconnect_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(lateconnect_reqnv, nghttp3_arraylen(lateconnect_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(duppath_reqnv, nghttp3_arraylen(duppath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcl_reqnv, nghttp3_arraylen(badcl_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(dupcl_reqnv, nghttp3_arraylen(dupcl_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(emptycl_reqnv, nghttp3_arraylen(emptycl_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(largestcl_reqnv, nghttp3_arraylen(largestcl_reqnv), 0);
  check_http_req_header(toolargecl_reqnv, nghttp3_arraylen(toolargecl_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(fartoolargecl_reqnv,
                        nghttp3_arraylen(fartoolargecl_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badhd_reqnv, nghttp3_arraylen(badhd_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badauthority_reqnv,
                        nghttp3_arraylen(badauthority_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badhdbtw_reqnv, nghttp3_arraylen(badhdbtw_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(asteriskget1_reqnv,
                        nghttp3_arraylen(asteriskget1_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(asteriskget2_reqnv,
                        nghttp3_arraylen(asteriskget2_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(asteriskoptions1_reqnv,
                        nghttp3_arraylen(asteriskoptions1_reqnv), 0);
  check_http_req_header(asteriskoptions2_reqnv,
                        nghttp3_arraylen(asteriskoptions2_reqnv), 0);
  check_http_req_header(invalidname_reqnv, nghttp3_arraylen(invalidname_reqnv),
                        0);
  check_http_req_header(invalidvalue_reqnv,
                        nghttp3_arraylen(invalidvalue_reqnv), 0);
  check_http_req_header(connectproto_reqnv,
                        nghttp3_arraylen(connectproto_reqnv), 0);
  check_http_req_header(connectprotoget_reqnv,
                        nghttp3_arraylen(connectprotoget_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(connectprotonopath_reqnv,
                        nghttp3_arraylen(connectprotonopath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(connectprotonoauth_reqnv,
                        nghttp3_arraylen(connectprotonoauth_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(regularconnect_reqnv,
                        nghttp3_arraylen(regularconnect_reqnv), 0);
  check_http_req_header(emptyscheme_reqnv, nghttp3_arraylen(emptyscheme_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badprefixscheme_reqnv,
                        nghttp3_arraylen(badprefixscheme_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcharscheme_reqnv,
                        nghttp3_arraylen(badcharscheme_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(allcharscheme_reqnv,
                        nghttp3_arraylen(allcharscheme_reqnv), 0);
  check_http_req_header(emptymethod_reqnv, nghttp3_arraylen(emptymethod_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcharmethod_reqnv,
                        nghttp3_arraylen(badcharmethod_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(emptyhttpspath_reqnv,
                        nghttp3_arraylen(emptyhttpspath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(emptyhttppath_reqnv,
                        nghttp3_arraylen(emptyhttppath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(emptypath_reqnv, nghttp3_arraylen(emptypath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcharpath_reqnv, nghttp3_arraylen(badcharpath_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(headmethod_reqnv, nghttp3_arraylen(headmethod_reqnv),
                        0);
  check_http_req_header(dupproto_reqnv, nghttp3_arraylen(dupproto_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(emptyproto_reqnv, nghttp3_arraylen(emptyproto_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(listproto_reqnv, nghttp3_arraylen(listproto_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcharproto_reqnv,
                        nghttp3_arraylen(badcharproto_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(badcharhost_reqnv, nghttp3_arraylen(badcharhost_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(duphost_reqnv, nghttp3_arraylen(duphost_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(invalidte_reqnv, nghttp3_arraylen(invalidte_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
  check_http_req_header(te_reqnv, nghttp3_arraylen(te_reqnv), 0);
  check_http_req_header(badcharpriority_reqnv,
                        nghttp3_arraylen(badcharpriority_reqnv), 0);
  check_http_req_header(dupbadcharpriority_reqnv,
                        nghttp3_arraylen(dupbadcharpriority_reqnv), 0);
  check_http_req_header(unknownpseudohd_reqnv,
                        nghttp3_arraylen(unknownpseudohd_reqnv),
                        NGHTTP3_ERR_MALFORMED_HTTP_HEADER);
}

void test_nghttp3_conn_http_content_length(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  nghttp3_stream *stream;
  static const nghttp3_nv reqnv[] = {
    MAKE_NV(":path", "/"),        MAKE_NV(":method", "PUT"),
    MAKE_NV(":scheme", "https"),  MAKE_NV("te", "trailers"),
    MAKE_NV("host", "localhost"), MAKE_NV("content-length", "9000000000"),
  };
  static const nghttp3_nv resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("te", "trailers"),
    MAKE_NV("content-length", "9000000000"),
  };
  static const nghttp3_nv cl204_resnv[] = {
    MAKE_NV(":status", "204"),
    MAKE_NV("content-length", "9000000000"),
  };

  /* client */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(9000000000LL, ==, stream->rx.http.content_length);
  assert_int32(200, ==, stream->rx.http.status_code);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)cl204_resnv,
    .nvlen = nghttp3_arraylen(cl204_resnv),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nghttp3_conn_create_stream(conn, &stream, 4);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  stream->rx.http.flags |= NGHTTP3_HTTP_FLAG_METH_CONNECT;

  sconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(-1, ==, stream->rx.http.content_length);
  assert_int32(204, ==, stream->rx.http.status_code);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* server */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_int64(9000000000LL, ==, stream->rx.http.content_length);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_content_length_mismatch(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv reqnv[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "PUT"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV("content-length", "20"),
  };
  static const nghttp3_nv resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("content-length", "20"),
  };
  static const nghttp3_nv trnv[] = {
    MAKE_NV("foo", "bar"),
  };
  static const nghttp3_callbacks callbacks = {
    .end_headers = end_headers,
    .end_trailers = end_trailers,
    .end_stream = end_stream,
  };
  int rv;
  nghttp3_stream *stream;
  userdata ud;
  conn_options opts;

  /* content-length is 20, but no DATA is present and see fin */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* content-length is 20, but no DATA is present and stream is
     reset */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  rv = nghttp3_conn_shutdown_stream_read(conn, 0);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* content-length is 20, but server receives 21 bytes DATA. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 21);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Check client side as well */

  /* content-length is 20, but no DATA is present and see fin */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* content-length is 20, but no DATA is present and stream is
     reset */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  rv = nghttp3_conn_shutdown_stream_read(conn, 0);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* content-length is 20, but server receives 21 bytes DATA. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 21);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* If stream ends with a field section (fin), and HTTP message is
     malformed, application must not be told the end of stream via
     end_headers or end_trailers callback. */

  /* content-length is 20, but no DATA is present and see fin */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);
  assert_size(0, ==, ud.end_headers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* content-length is 20, but 19 bytes DATA is followed by trailers
     and see fin */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 19);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);
  assert_size(1, ==, ud.end_headers_cb.ncalled);
  assert_size(0, ==, ud.end_trailers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Check client side as well */

  /* content-length is 20, but no DATA is present and see fin */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);
  assert_size(0, ==, ud.end_headers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_non_final_response(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv infonv[] = {
    MAKE_NV(":status", "103"),
  };
  static const nghttp3_nv resnv[] = {
    MAKE_NV(":status", "204"),
  };
  static const nghttp3_nv trnv[] = {
    MAKE_NV("my-status", "ok"),
  };
  static const nghttp3_callbacks callbacks = {
    .end_headers = end_headers,
    .end_stream = end_stream,
  };
  nghttp3_stream *stream;
  userdata ud;
  conn_options opts;

  /* non-final followed by DATA is illegal.  */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)infonv,
    .nvlen = nghttp3_arraylen(infonv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 0);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* 2 non-finals followed by final headers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)infonv,
    .nvlen = nghttp3_arraylen(infonv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* non-finals followed by trailers; this trailer is treated as
     another non-final or final header fields.  Since it does not
     include mandatory header field, it is treated as error. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)infonv,
    .nvlen = nghttp3_arraylen(infonv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* non-final without final response and see fin */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)infonv,
    .nvlen = nghttp3_arraylen(infonv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);
  assert_size(0, ==, ud.end_headers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_trailers(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv reqnv[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "PUT"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":scheme", "https"),
  };
  static const nghttp3_nv connect_reqnv[] = {
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost"),
  };
  static const nghttp3_nv trnv[] = {
    MAKE_NV("foo", "bar"),
  };
  static const nghttp3_nv clnv[] = {
    MAKE_NV("content-length", "0"),
  };
  static const nghttp3_nv host_trnv[] = {
    MAKE_NV("host", "localhost"),
    MAKE_NV("foo", "bar"),
  };
  nghttp3_stream *stream;
  userdata ud;
  nghttp3_callbacks callbacks;
  conn_options opts;

  /* final response followed by trailers */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* trailers contain :status */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Receiving 2 trailers HEADERS is invalid*/
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* We don't expect response trailers after HEADERS with CONNECT
     request */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, connect_reqnv,
                                     nghttp3_arraylen(connect_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* The response trailers in CONNECT stream after HEADERS are
     acceptable if the status code is not 2xx. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, connect_reqnv,
                                     nghttp3_arraylen(connect_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* We don't expect response trailers after DATA with CONNECT
     request */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 99);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, connect_reqnv,
                                     nghttp3_arraylen(connect_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* The response trailers after DATA in CONNECT stream are acceptable
     if the status code is not 2xx. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 99);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, connect_reqnv,
                                     nghttp3_arraylen(connect_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 99, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* request followed by trailers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* request followed by trailers which contains pseudo headers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* request followed by 2 trailers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* We don't expect trailers after HEADERS with CONNECT request */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)connect_reqnv,
    .nvlen = nghttp3_arraylen(connect_reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* We don't expect trailers after DATA with CONNECT request */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)connect_reqnv,
    .nvlen = nghttp3_arraylen(connect_reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 11);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trnv,
    .nvlen = nghttp3_arraylen(trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* server: content-length in request trailers is ignored and
     removed. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)clnv,
    .nvlen = nghttp3_arraylen(clnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  callbacks = (nghttp3_callbacks){
    .recv_trailer = recv_trailer,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  ud.recv_trailer_cb.ncalled = 0;
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_size(0, ==, ud.recv_trailer_cb.ncalled);

  stream = nghttp3_conn_find_stream(conn, 0);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* client: content-length in request trailers is ignored and
     removed. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)clnv,
    .nvlen = nghttp3_arraylen(clnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  callbacks = (nghttp3_callbacks){
    .recv_trailer = recv_trailer,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  ud.recv_trailer_cb.ncalled = 0;
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_size(0, ==, ud.recv_trailer_cb.ncalled);

  stream = nghttp3_conn_find_stream(conn, 0);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* trailer contains host which is ignored. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)host_trnv,
    .nvlen = nghttp3_arraylen(host_trnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  callbacks = (nghttp3_callbacks){
    .recv_trailer = recv_trailer,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  ud.recv_trailer_cb.ncalled = 0;
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_size(1, ==, ud.recv_trailer_cb.ncalled);

  stream = nghttp3_conn_find_stream(conn, 0);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_ignore_content_length(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv reqnv[] = {
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV("content-length", "999999"),
  };
  static const nghttp3_nv resnv[] = {
    MAKE_NV(":status", "304"),
    MAKE_NV("content-length", "20"),
  };
  static const nghttp3_nv cl_resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("content-length", "0"),
  };
  static const nghttp3_nv cl_404_resnv[] = {
    MAKE_NV(":status", "404"),
    MAKE_NV("content-length", "100"),
  };
  int rv;
  nghttp3_stream *stream;

  /* If status code is 304, content-length must be ignored. */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(0, ==, stream->rx.http.content_length);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* If method is CONNECT, content-length must be ignored. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_int64(-1, ==, stream->rx.http.content_length);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Content-Length in 200 response to CONNECT is ignored */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)cl_resnv,
    .nvlen = nghttp3_arraylen(cl_resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  stream->rx.http.flags |= NGHTTP3_HTTP_FLAG_METH_CONNECT;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(-1, ==, stream->rx.http.content_length);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Content-Length in non-2xx response to CONNECT is not ignored */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)cl_404_resnv,
    .nvlen = nghttp3_arraylen(cl_404_resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  stream->rx.http.flags |= NGHTTP3_HTTP_FLAG_METH_CONNECT;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(100, ==, stream->rx.http.content_length);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_record_request_method(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv connect_reqnv[] = {
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "CONNECT"),
  };
  static const nghttp3_nv head_reqnv[] = {
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":method", "HEAD"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":path", "/"),
  };
  static const nghttp3_nv resnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("content-length", "1000000007"),
  };
  nghttp3_stream *stream;

  /* content-length is not allowed with 200 status code in response to
     CONNECT request.  Just ignore it. */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, connect_reqnv,
                                     nghttp3_arraylen(connect_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(-1, ==, stream->rx.http.content_length);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* The content-length in response to HEAD request must be
     ignored. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resnv,
    .nvlen = nghttp3_arraylen(resnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_client(&conn);
  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->rx.hstate = NGHTTP3_HTTP_STATE_RESP_INITIAL;
  nghttp3_http_record_request_method(stream, head_reqnv,
                                     nghttp3_arraylen(head_reqnv));

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_int64(0, ==, stream->rx.http.content_length);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_http_error(void) {
  uint8_t rawbuf[4096];
  nghttp3_buf buf, ebuf;
  nghttp3_frame fr;
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .stop_sending = stop_sending,
    .reset_stream = reset_stream,
  };
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  nghttp3_settings settings;
  static const nghttp3_nv dupschemenv[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":scheme", "https"),
  };
  static const nghttp3_nv noschemenv[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "localhost"),
  };
  nghttp3_stream *stream;
  conn_options opts;

  nghttp3_settings_default(&settings);
  settings.qpack_max_dtable_capacity = 4096;
  settings.qpack_blocked_streams = 100;

  /* duplicated :scheme */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)dupschemenv,
    .nvlen = nghttp3_arraylen(dupschemenv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* without :scheme */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)noschemenv,
    .nvlen = nghttp3_arraylen(noschemenv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* error on blocked stream */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  nghttp3_buf_init(&ebuf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)noschemenv,
    .nvlen = nghttp3_arraylen(noschemenv),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff(sconsumed, !=, (nghttp3_ssize)nghttp3_buf_len(&buf));

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_size(0, !=, nghttp3_ringbuf_len(&stream->inq));

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 6, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(
    conn, 6, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);

  nghttp3_buf_free(&ebuf, mem);
  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_qpack_blocked_stream(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .deferred_consume = deferred_consume,
    .stream_close2 = stream_close2,
    .end_headers = end_headers,
    .end_trailers = end_trailers,
    .end_stream = end_stream,
  };
  static const nghttp3_nv resclnv[] = {
    MAKE_NV(":status", "200"),
    MAKE_NV("server", "nghttp3"),
    MAKE_NV("content-length", "20"),
  };
  static const nghttp3_nv trailer_nva[] = {
    {
      .name = (uint8_t *)"foo",
      .value = (uint8_t *)"bar",
      .namelen = 3,
      .valuelen = 3,
      .flags = NGHTTP3_NV_FLAG_TRY_INDEX,
    },
  };
  nghttp3_settings settings;
  nghttp3_qpack_encoder qenc;
  int rv;
  nghttp3_buf ebuf;
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_ssize sconsumed;
  size_t buffered_datalen;
  nghttp3_stream *stream;
  userdata ud = {0};
  conn_options opts;
  uint8_t *p;
  size_t elen;
  size_t trailerlen;

  nghttp3_settings_default(&settings);
  settings.qpack_max_dtable_capacity = 4096;
  settings.qpack_blocked_streams = 100;

  /* If client has received all stream data, the deletion of QPACK
     blocked stream is deferred to the moment when it is unblocked */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_bind_qpack_streams(conn, 2, 6);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);

  buffered_datalen = nghttp3_buf_len(&buf) - (size_t)sconsumed;

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_data(&buf, 1111);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, sconsumed);

  buffered_datalen += nghttp3_buf_len(&buf);
  stream = nghttp3_conn_find_stream(conn, 0);

  assert_size(buffered_datalen, ==,
              nghttp3_stream_get_buffered_datalen(stream));

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_CLOSED);
  assert_false(nghttp3_conn_is_stream_writable2(conn, 0));
  assert_size(0, ==, ud.stream_close2.ncalled);
  assert_size(0, ==, ud.deferred_consume_cb.consumed_total);
  assert_false(nghttp3_conn_is_stream_writable2(conn, 0));
  assert_null(nghttp3_conn_get_next_tx_stream(conn));

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_not_null(nghttp3_conn_find_stream(conn, 0));

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&ebuf), ==, sconsumed);
  assert_null(nghttp3_conn_find_stream(conn, 0));
  /* The payload of DATA frame is consumed by application. */
  assert_size(buffered_datalen - 1111, ==,
              ud.deferred_consume_cb.consumed_total);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_uint32(NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET |
                  NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET,
                ==, ud.stream_close2.flags);
  assert_int64(0, ==, ud.stream_close2.stream_id);
  assert_uint64(NGHTTP3_H3_NO_ERROR, ==, ud.stream_close2.rx_app_error_code);
  assert_uint64(NGHTTP3_H3_NO_ERROR, ==, ud.stream_close2.tx_app_error_code);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Closing QUIC stream deletes a stream that is blocked by QPACK if
     it has not received all stream data */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);

  buffered_datalen = nghttp3_buf_len(&buf) - (size_t)sconsumed;

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_REQUEST_CANCELLED);

  assert_int(0, ==, rv);
  assert_null(nghttp3_conn_find_stream(conn, 0));
  assert_size(buffered_datalen, ==, ud.deferred_consume_cb.consumed_total);
  assert_size(1, ==, ud.stream_close2.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Stream that is blocked receives HEADERS which has empty
     representation (that is only include Header Block Prefix) */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_bind_qpack_streams(conn, 2, 6);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  assert(nghttp3_buf_len(&buf) > 4);

  /* Craft empty HEADERS (just leave Header Block Prefix) */
  buf.pos[1] = 2;
  /* Write garbage to continue to read stream */
  buf.pos[4] = 0xFF;

  sconsumed = nghttp3_conn_read_stream2(
    conn, 0, buf.pos, 5 /* Frame header + Header Block Prefix */,
    /* fin = */ 1, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_CLOSED);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_not_null(nghttp3_conn_find_stream(conn, 0));

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_HEADER, ==, sconsumed);
  assert_not_null(nghttp3_conn_find_stream(conn, 0));

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Stream that is blocked at the end of HEADERS which has empty
     representation (that is only include Header Block Prefix) is
     resumed when it is unblocked even if no stream data is
     buffered. */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  /* Response HEADERS does not refer to dynamic table. */
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  p = buf.last;

  /* Trailer HEADERS refers to dynamic table. */
  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  assert(buf.last - p > 4);

  /* Craft empty HEADERS (just leave Header Block Prefix) */
  p[1] = 2;
  buf.last = p + 4;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, nghttp3_stream_get_buffered_datalen(stream));
  assert_size(0, ==, ud.end_trailers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&ebuf), ==, sconsumed);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(1, ==, ud.end_trailers_cb.ncalled);
  assert_size(1, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Closing a stream blocked at the end of a prefix-only HEADERS
     frame defers deletion until it is unblocked, even with no
     buffered stream data. */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  /* Response HEADERS does not refer to dynamic table. */
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  p = buf.last;

  /* Trailer HEADERS refers to dynamic table. */
  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  assert(buf.last - p > 4);

  /* Craft empty HEADERS (just leave Header Block Prefix) */
  p[1] = 2;
  buf.last = p + 4;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, nghttp3_stream_get_buffered_datalen(stream));
  assert_size(0, ==, ud.end_trailers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);
  assert_not_null(nghttp3_conn_find_stream(conn, 0));
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_CLOSED);
  assert_size(0, ==, ud.stream_close2.ncalled);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&ebuf), ==, sconsumed);
  assert_null(nghttp3_conn_find_stream(conn, 0));
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_size(1, ==, ud.end_trailers_cb.ncalled);
  assert_size(1, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* If a blocked stream ends with a field section (fin), and HTTP
     message is malformed, application must not be told the end of
     stream via end_headers callback when the stream is unblocked. */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  /* content-length is 20, but no DATA is present and see fin */
  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resclnv,
    .nvlen = nghttp3_arraylen(resclnv),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(0, <, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, ud.end_headers_cb.ncalled);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, ud.end_headers_cb.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Stream that is blocked again while its buffered data is processed
     does not keep the memory for the data that has been processed,
     and reported as consumed. */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_reset(&buf);

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  ud = (userdata){0};
  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_conn_bind_qpack_streams(conn, 2, 6);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 3000);

  elen = nghttp3_buf_len(&ebuf);
  p = buf.last;

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trailer_nva,
    .nvlen = nghttp3_arraylen(trailer_nva),
  };

  /* Trailer HEADERS refers to the entry that is inserted after the
     ones response HEADERS refers to. */
  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  assert(nghttp3_buf_len(&ebuf) > elen);

  trailerlen = (size_t)(buf.last - p);

  assert(trailerlen > 4);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(0, <, sconsumed);

  buffered_datalen = nghttp3_buf_len(&buf) - (size_t)sconsumed;
  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(buffered_datalen, ==,
              nghttp3_stream_get_buffered_datalen(stream));
  assert_size(1, ==, nghttp3_ringbuf_len(&stream->inq));
  assert_size(
    NGHTTP3_STREAM_MIN_INQ_BUFLEN, <,
    nghttp3_buf_cap((nghttp3_buf *)nghttp3_ringbuf_get(&stream->inq, 0)));

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  /* Unblock response HEADERS only. */
  sconsumed = nghttp3_conn_read_stream2(conn, 7, ebuf.pos, elen,
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)elen, ==, sconsumed);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, ud.end_trailers_cb.ncalled);

  /* Frame header and Header Block Prefix of trailer HEADERS have
     been processed. */
  buffered_datalen = trailerlen - 4;

  assert_size(NGHTTP3_STREAM_MIN_INQ_BUFLEN, >, buffered_datalen);
  assert_size(buffered_datalen, ==,
              nghttp3_stream_get_buffered_datalen(stream));
  assert_size(1, ==, nghttp3_ringbuf_len(&stream->inq));
  assert_size(
    NGHTTP3_STREAM_MIN_INQ_BUFLEN, ==,
    nghttp3_buf_cap((nghttp3_buf *)nghttp3_ringbuf_get(&stream->inq, 0)));

  sconsumed = nghttp3_conn_read_stream2(conn, 7, ebuf.pos + elen,
                                        nghttp3_buf_len(&ebuf) - elen,
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&ebuf) - elen), ==, sconsumed);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_QPACK_DECODE_BLOCKED);
  assert_size(0, ==, nghttp3_stream_get_buffered_datalen(stream));
  assert_size(1, ==, ud.end_trailers_cb.ncalled);
  assert_size(1, ==, ud.end_stream_cb.ncalled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);
}

void test_nghttp3_conn_qpack_decoder_cancel_stream(void) {
  nghttp3_conn *conn;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  nghttp3_buf *buf;
  int64_t stream_id;
  int fin;
  uint64_t len;
  size_t i;
  int rv;

  /* Cancel streams and make QPACK decoder buffer grow, which makes
     conn use custom sized shared buffer. */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  for (i = 0; i < NGHTTP3_STREAM_MIN_CHUNK_SIZE; ++i) {
    rv = nghttp3_qpack_decoder_cancel_stream(&conn->qdec, (int64_t)i);

    assert_int(0, ==, rv);
  }

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(conn->tx.qdec->node.id, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  buf = nghttp3_ringbuf_get(&conn->tx.qdec->chunks,
                            nghttp3_ringbuf_len(&conn->tx.qdec->chunks) - 1);

  assert_size(NGHTTP3_STREAM_MIN_CHUNK_SIZE, <, nghttp3_buf_cap(buf));

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id,
                                   nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_conn_del(conn);

  /* QPACK decoder buffer is not drained while too much QPACK decoder
     stream data is left unacknowledged, so that the limit of QPACK
     decoder buffer is effective. */
  setup_default_server(&conn);
  conn_write_initial_streams(conn);

  /* Each Stream Cancellation is at least 1 byte long. */
  for (i = 0; i < NGHTTP3_QPACK_MAX_UNACKED_DECODERLEN; ++i) {
    rv = nghttp3_qpack_decoder_cancel_stream(&conn->qdec, (int64_t)(i * 4));

    assert_int(0, ==, rv);

    sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    if (sveccnt == 0) {
      break;
    }

    assert_int64(conn->tx.qdec->node.id, ==, stream_id);
    assert_ptrdiff(1, ==, sveccnt);
    assert_size(0, ==, nghttp3_buf_len(&conn->qdec.dbuf));

    rv = nghttp3_conn_add_write_offset(conn, stream_id, vec[0].len);

    assert_int(0, ==, rv);
  }

  assert_ptrdiff(0, ==, sveccnt);

  len = conn->tx.qdec->tx.offset - conn->tx.qdec->ack_offset;

  assert_uint64(NGHTTP3_QPACK_MAX_UNACKED_DECODERLEN, <=, len);
  assert_uint64(NGHTTP3_QPACK_MAX_UNACKED_DECODERLEN + 10, >, len);
  assert_size(0, <, nghttp3_buf_len(&conn->qdec.dbuf));

  /* QPACK decoder buffer overflows if a remote endpoint keeps not
     acknowledging QPACK decoder stream. */
  for (;; ++i) {
    rv = nghttp3_qpack_decoder_cancel_stream(&conn->qdec, (int64_t)(i * 4));
    if (rv != 0) {
      break;
    }

    sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    assert_ptrdiff(0, ==, sveccnt);
  }

  assert_int(NGHTTP3_ERR_QPACK_FATAL, ==, rv);
  assert_uint64(len, ==, conn->tx.qdec->tx.offset - conn->tx.qdec->ack_offset);

  /* Draining QPACK decoder buffer is resumed when the data is
     acknowledged. */
  rv = nghttp3_conn_add_ack_offset(conn, conn->tx.qdec->node.id, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(conn->tx.qdec->node.id, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_size(0, ==, nghttp3_buf_len(&conn->qdec.dbuf));

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_just_fin(void) {
  nghttp3_conn *conn;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int rv;
  int64_t stream_id;
  nghttp3_data_reader dr;
  int fin;
  userdata ud = {0};
  conn_options opts;

  opts = (conn_options){
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  /* No DATA frame header */
  dr.read_data = step_read_data;
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  /* Just fin */
  ud.data.nblock = 1;
  dr.read_data = block_then_step_read_data;

  rv = nghttp3_conn_submit_request(conn, 4, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(4, ==, stream_id);
  assert_false(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  /* Resume stream 4 because it was blocked */
  nghttp3_conn_resume_stream(conn, 4);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
  assert_int64(4, ==, stream_id);
  assert_true(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
  assert_int64(-1, ==, stream_id);
  assert_false(fin);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_submit_response_read_blocked(void) {
  nghttp3_conn *conn;
  nghttp3_stream *stream;
  int rv;
  nghttp3_vec vec[256];
  int fin;
  int64_t stream_id;
  nghttp3_ssize sveccnt;
  static const nghttp3_data_reader dr = {step_then_block_read_data};
  userdata ud;
  conn_options opts;

  /* Make sure that flushing serialized data while
     NGHTTP3_STREAM_FLAG_READ_DATA_BLOCKED is set does not cause any
     error */
  opts = (conn_options){
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  conn_write_initial_streams(conn);
  conn->remote.bidi.max_client_streams = 1;

  nghttp3_conn_create_stream(conn, &stream, 0);

  ud.data.left = 1000;
  ud.data.step = 1000;
  rv = nghttp3_conn_submit_response(conn, 0, resp_nva,
                                    nghttp3_arraylen(resp_nva), &dr);

  assert_int(0, ==, rv);

  for (;;) {
    sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    assert_ptrdiff(0, <=, sveccnt);

    if (sveccnt <= 0) {
      break;
    }

    rv = nghttp3_conn_add_write_offset(conn, stream_id, 1);

    assert_int(0, ==, rv);
  }

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_submit_info(void) {
  nghttp3_conn *conn;
  static const nghttp3_nv nva[] = {
    MAKE_NV("foo", "bar"),
  };
  nghttp3_stream *stream;
  int rv;
  nghttp3_vec vec[256];
  int fin;
  int64_t stream_id;
  nghttp3_ssize sveccnt;

  setup_default_server(&conn);
  conn_write_initial_streams(conn);

  nghttp3_conn_create_stream(conn, &stream, 0);

  rv = nghttp3_conn_submit_info(conn, 0, nva, nghttp3_arraylen(nva));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);

  nghttp3_conn_del(conn);

  /* Empty header block is written, and its buffer is released when it
     is acknowledged. */
  setup_default_server(&conn);
  conn_write_initial_streams(conn);

  nghttp3_conn_create_stream(conn, &stream, 0);

  rv = nghttp3_conn_submit_info(conn, 0, NULL, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);
  assert_size(4, ==, vec[0].len);
  assert_memory_equal(4, "\x01\x02\x00\x00", vec[0].base);

  rv = nghttp3_conn_add_write_offset(conn, 0, 4);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_ringbuf_len(&stream->chunks));

  rv = nghttp3_conn_add_ack_offset(conn, 0, 4);

  assert_int(0, ==, rv);
  assert_size(0, ==, nghttp3_ringbuf_len(&stream->outq));
  assert_size(0, ==, nghttp3_ringbuf_len(&stream->chunks));

  nghttp3_conn_del(conn);

  /* Submitting non-final response against non-existing stream is
     treated as error. */
  setup_default_server(&conn);

  rv = nghttp3_conn_submit_info(conn, 0, nva, nghttp3_arraylen(nva));

  assert_int(NGHTTP3_ERR_STREAM_NOT_FOUND, ==, rv);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_recv_uni(void) {
  static const nghttp3_callbacks callbacks = {
    .stream_close2 = stream_close2,
  };
  nghttp3_conn *conn;
  nghttp3_ssize nread;
  uint8_t buf[256];
  size_t i;
  userdata ud;
  conn_options opts;

  /* 0 length unidirectional stream must be ignored */
  setup_default_client(&conn);

  nread = nghttp3_conn_read_stream2(conn, 3, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nread);
  assert_null(nghttp3_conn_find_stream(conn, 3));

  nghttp3_conn_del(conn);

  /* 0 length unidirectional stream; first get 0 length without fin,
     and then get 0 length with fin. */
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  nread = nghttp3_conn_read_stream2(conn, 3, NULL, 0, /* fin = */ 0, 0);

  assert_ptrdiff(0, ==, nread);
  assert_not_null(nghttp3_conn_find_stream(conn, 3));

  ud = (userdata){0};
  nread = nghttp3_conn_read_stream2(conn, 3, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nread);
  assert_null(nghttp3_conn_find_stream(conn, 3));
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_uint32(NGHTTP3_STREAM_CLOSE_FLAG_NONE, ==, ud.stream_close2.flags);
  assert_int64(3, ==, ud.stream_close2.stream_id);

  nghttp3_conn_del(conn);

  /* Fin while reading stream header is treated as error. */
  setup_default_client(&conn);

  /* 4 bytes integer */
  buf[0] = 0xC0;
  nread = nghttp3_conn_read_stream2(conn, 3, buf, 1, /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nread);
  assert_not_null(nghttp3_conn_find_stream(conn, 3));

  nread = nghttp3_conn_read_stream2(conn, 3, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_GENERAL_PROTOCOL_ERROR, ==, nread);

  nghttp3_conn_del(conn);

  /* Receiving a push stream is treated as error. */
  setup_default_client(&conn);

  buf[0] = NGHTTP3_STREAM_TYPE_PUSH;
  nread = nghttp3_conn_read_stream2(conn, 3, buf, 1, /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_STREAM_CREATION_ERROR, ==, nread);

  nghttp3_conn_del(conn);

  /* Receiving too many unknown stream types */
  setup_default_client(&conn);

  buf[0] = 0x3F;

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), buf, 1,
                                      /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nread);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), buf, 1,
                                    /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nread);

  nghttp3_conn_del(conn);

  /* Receiving too many unknown stream types with fin */
  setup_default_client(&conn);

  buf[0] = 0x3F;

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), buf, 1,
                                      /* fin = */ 1, 0);

    assert_ptrdiff(1, ==, nread);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), buf, 1,
                                    /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nread);

  nghttp3_conn_del(conn);

  /* Receiving too many 0 length unidirectional streams */
  setup_default_client(&conn);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), NULL, 0,
                                      /* fin = */ 1, 0);

    assert_ptrdiff(0, ==, nread);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x3), NULL, 0,
                                    /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nread);

  nghttp3_conn_del(conn);

  /* Receiving too many 0 length unidirectional streams (server) */
  setup_default_server(&conn);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x2), NULL, 0,
                                      /* fin = */ 1, 0);

    assert_ptrdiff(0, ==, nread);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nread = nghttp3_conn_read_stream2(conn, (int64_t)((i << 2) | 0x2), NULL, 0,
                                    /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nread);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_recv_goaway(void) {
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .shutdown = conn_shutdown,
  };
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  int rv;
  size_t i;
  nghttp3_stream *stream;
  userdata ud = {0};
  conn_options opts;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Client receives GOAWAY */
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 12,
  };

  nghttp3_write_frame(&buf, &fr);

  ud.shutdown_cb.ncalled = 0;
  ud.shutdown_cb.id = 0;
  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_true(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_RECVED);
  assert_int64(12, ==, conn->rx.goaway_id);
  assert_size(1, ==, ud.shutdown_cb.ncalled);
  assert_int64(12, ==, ud.shutdown_cb.id);

  /* Cannot submit request anymore */
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(NGHTTP3_ERR_CONN_CLOSING, ==, rv);

  nghttp3_conn_del(conn);

  /* Receiving GOAWAY with increased ID is treated as error */
  nghttp3_buf_reset(&buf);
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 12,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 16,
  };

  nghttp3_write_frame(&buf, &fr);

  ud.shutdown_cb.ncalled = 0;
  ud.shutdown_cb.id = 0;
  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_ID_ERROR, ==, nconsumed);
  assert_true(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_RECVED);
  assert_int64(12, ==, conn->rx.goaway_id);
  assert_size(1, ==, ud.shutdown_cb.ncalled);
  assert_int64(12, ==, ud.shutdown_cb.id);

  nghttp3_conn_del(conn);

  /* Server receives GOAWAY */
  nghttp3_buf_reset(&buf);
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 101,
  };

  nghttp3_write_frame(&buf, &fr);

  ud.shutdown_cb.ncalled = 0;
  ud.shutdown_cb.id = 0;
  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_true(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_RECVED);
  assert_int64(101, ==, conn->rx.goaway_id);
  assert_size(1, ==, ud.shutdown_cb.ncalled);
  assert_int64(101, ==, ud.shutdown_cb.id);

  nghttp3_conn_del(conn);

  /* Receive GOAWAY without Stream ID */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_GOAWAY);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive GOAWAY with extra bytes after Stream ID */
  nghttp3_buf_reset(&buf);
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_GOAWAY);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(8) + 3);
  buf.last = nghttp3_put_uvarint(buf.last, 8);
  /* Extra bytes look like another GOAWAY frame. */
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_GOAWAY);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(4));
  buf.last = nghttp3_put_uvarint(buf.last, 4);

  ud.shutdown_cb.ncalled = 0;
  ud.shutdown_cb.id = 0;
  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);
  assert_false(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_RECVED);
  assert_size(0, ==, ud.shutdown_cb.ncalled);

  nghttp3_conn_del(conn);

  /* Receive GOAWAY with extra bytes after Stream ID in 1 byte at a
     time */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_GOAWAY);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(0xFF1) + 1);
  buf.last = nghttp3_put_uvarint(buf.last, 0xFF1);

  for (i = 0; i < nghttp3_buf_len(&buf) - 1; ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);
  assert_false(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_RECVED);

  nghttp3_conn_del(conn);

  /* Client receives GOAWAY with server bidirectional stream ID */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 1,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_ID_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Read GOAWAY in 1 byte at a time */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 0xFF1,
  };

  nghttp3_write_frame(&buf, &fr);

  for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Receiving too many GOAWAY frames with the same Stream ID is
     suspicious */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  conn_read_control_stream(conn, 3, &fr);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 0xEEEC,
  };

  nghttp3_write_frame(&buf, &fr);

  /* The first GOAWAY is not counted toward glitch counter. */
  for (i = 0; i < conn->local.settings.glitch_ratelim_burst + 1; ++i) {
    nconsumed = nghttp3_conn_read_stream2(
      conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving too many GOAWAY frames with the decreasing Stream ID is
     suspicious */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  conn_read_control_stream(conn, 3, &fr);

  /* The first GOAWAY is not counted toward glitch counter. */
  for (i = 0; i < conn->local.settings.glitch_ratelim_burst + 1; ++i) {
    nghttp3_buf_reset(&buf);

    fr.goaway = (nghttp3_frame_goaway){
      .type = NGHTTP3_FRAME_GOAWAY,
      .id = (int64_t)(conn->local.settings.glitch_ratelim_burst + 1 - i) * 4,
    };

    nghttp3_write_frame(&buf, &fr);

    nconsumed = nghttp3_conn_read_stream2(
      conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);
  assert_int64(4, ==, conn->rx.goaway_id);

  nghttp3_buf_reset(&buf);

  fr.goaway = (nghttp3_frame_goaway){
    .type = NGHTTP3_FRAME_GOAWAY,
    .id = 0,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_shutdown_server(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .stop_sending = stop_sending,
    .reset_stream = reset_stream,
  };
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_stream *stream;
  nghttp3_qpack_encoder qenc;
  int rv;
  userdata ud;
  nghttp3_ssize sveccnt;
  nghttp3_vec vec[256];
  int64_t stream_id;
  int fin;
  conn_options opts;
  size_t i;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Server sends GOAWAY and rejects stream whose ID is greater than
     or equal to the ID in GOAWAY. */
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  conn_write_initial_streams(conn);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 4, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_int64(4, ==, conn->rx.max_stream_id_bidi);

  rv = nghttp3_conn_shutdown(conn);

  assert_int(0, ==, rv);
  assert_true(conn->flags & NGHTTP3_CONN_FLAG_GOAWAY_QUEUED);
  assert_int64(8, ==, conn->tx.goaway_id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(3, ==, stream_id);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 8, &fr);

  ud = (userdata){0};
  nconsumed = nghttp3_conn_read_stream2(conn, 8, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_int64(8, ==, conn->rx.max_stream_id_bidi);
  assert_size(1, ==, ud.stop_sending_cb.ncalled);
  assert_int64(8, ==, ud.stop_sending_cb.stream_id);
  assert_uint64(NGHTTP3_H3_REQUEST_REJECTED, ==,
                ud.stop_sending_cb.app_error_code);
  assert_size(1, ==, ud.reset_stream_cb.ncalled);
  assert_int64(8, ==, ud.reset_stream_cb.stream_id);
  assert_uint64(NGHTTP3_H3_REQUEST_REJECTED, ==,
                ud.reset_stream_cb.app_error_code);

  stream = nghttp3_conn_find_stream(conn, 8);

  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  /* Calling nghttp3_conn_shutdown again does not send another GOAWAY,
     and the rejected stream does not increase the ID. */
  rv = nghttp3_conn_shutdown(conn);

  assert_int(0, ==, rv);
  assert_int64(8, ==, conn->tx.goaway_id);
  assert_size(0, ==, nghttp3_ringbuf_len(&conn->tx.ctrl->frq));

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Receiving too many streams that are rejected after GOAWAY */
  nghttp3_buf_reset(&buf);

  setup_default_server_with_options(&conn, opts);
  conn_write_initial_streams(conn);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  rv = nghttp3_conn_shutdown(conn);

  assert_int(0, ==, rv);
  assert_int64(0, ==, conn->tx.goaway_id);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, (int64_t)(i << 2), buf.pos,
                                          nghttp3_buf_len(&buf),
                                          /* fin = */ 1, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);
  assert_size(i, ==, ud.stop_sending_cb.ncalled);
  assert_size(i, ==, ud.reset_stream_cb.ncalled);

  nconsumed = nghttp3_conn_read_stream2(conn, (int64_t)(i << 2), buf.pos,
                                        nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);
  assert_size(i, ==, ud.stop_sending_cb.ncalled);
  assert_size(i, ==, ud.reset_stream_cb.ncalled);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_shutdown_client(void) {
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .stop_sending = stop_sending,
    .reset_stream = reset_stream,
  };
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  int rv;
  userdata ud;
  nghttp3_ssize sveccnt;
  nghttp3_vec vec[256];
  int64_t stream_id;
  int fin;
  conn_options opts;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Client sends GOAWAY and rejects PUSH_PROMISE whose ID is greater
     than or equal to the ID in GOAWAY. */
  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_shutdown(conn);

  assert_int(0, ==, rv);
  assert_int64(0, ==, conn->tx.goaway_id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(2, ==, stream_id);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_priority_update(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_frame fr;
  nghttp3_ssize nconsumed;
  uint8_t rawbuf[2048];
  nghttp3_buf buf;
  nghttp3_stream *stream;
  int rv;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/"),         MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),   MAKE_NV(":method", "GET"),
    MAKE_NV("priority", "u=5, i"),
  };
  size_t i;
  uint64_t payloadlen;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Receive PRIORITY_UPDATE and stream has not been created yet */
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(2, ==, stream->node.pri.urgency);
  assert_uint8(1, ==, stream->node.pri.inc);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* priority header field should not override the value set by
     PRIORITY_UPDATE frame. */
  assert_uint32(2, ==, stream->node.pri.urgency);
  assert_uint8(1, ==, stream->node.pri.inc);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE with 0 length priority field and stream
     has not been created yet */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(NGHTTP3_DEFAULT_URGENCY, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* priority header field should not override the value set by
     PRIORITY_UPDATE frame. */
  assert_uint32(NGHTTP3_DEFAULT_URGENCY, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE and stream has been created */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=6",
    .datalen = strlen("u=6"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(6, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE after stream has been closed without
     reading any stream data */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_REQUEST_CANCELLED);

  assert_int(NGHTTP3_ERR_STREAM_NOT_FOUND, ==, rv);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_null(nghttp3_conn_find_stream(conn, 0));
  assert_size(0, ==, conn->remote.bidi.num_streams);

  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE against non-existent push_promise */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE_PUSH_ID,
    .data = (uint8_t *)"u=6",
    .datalen = strlen("u=6"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_ID_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE and its Priority Field Value is larger
     than buffer */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_frame_write_priority_update_len(&payloadlen, &fr.priority_update);
  buf.last = nghttp3_frame_write_priority_update(buf.last, &fr.priority_update,
                                                 payloadlen + 10);
  memset(buf.last, ' ', 10);
  buf.last += 10;

  /* Make sure boundary check works when frame is fragmented. */
  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf) - 10,
                              /* fin = */ 0, 0);
  stream = nghttp3_conn_find_stream(conn, 2);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 10, ==, nconsumed);
  assert_int(NGHTTP3_CTRL_STREAM_STATE_IGN_FRAME, ==, stream->rstate.state);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + nconsumed, 10,
                                        /* fin = */ 0, 0);

  assert_ptrdiff(10, ==, nconsumed);
  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);
  assert_null(nghttp3_conn_find_stream(conn, 0));

  nghttp3_conn_del(conn);

  /* Ignore PRIORITY_UPDATE frame that has priority field longer than
     buffer size.  */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=1,aaaaa",
    .datalen = strlen("u=1,aaaaa"),
  };

  assert_size(sizeof(conn->rx.pri_fieldbuf), <, fr.priority_update.datalen);

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_null(stream);

  nghttp3_conn_del(conn);

  /* Process PRIORITY_UPDATE frame that has priority field equal to
     buffer size.  */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=1,aaaa",
    .datalen = strlen("u=1,aaaa"),
  };

  assert_size(sizeof(conn->rx.pri_fieldbuf), ==, fr.priority_update.datalen);

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(1, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_conn_del(conn);

  /* Process PRIORITY_UPDATE frame that has priority field equal to
     buffer size; frame is received in 2 separate calls.  */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=1,aaaa",
    .datalen = strlen("u=1,aaaa"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf) - 1,
                              /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&buf) - 1), ==, nconsumed);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos + nghttp3_buf_len(&buf) - 1, 1,
                              /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(1, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_conn_del(conn);

  /* PRIORITY_UPDATE frame contains invalid priority field. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=1,9x",
    .datalen = strlen("u=1,9x"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_GENERAL_PROTOCOL_ERROR, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_null(stream);

  nghttp3_conn_del(conn);

  /* Client receives PRIORITY_UPDATE frame */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive empty PRIORITY_UPDATE frame */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_PRIORITY_UPDATE);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE frame in 1 byte at a time */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 129);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .pri_elem_id = 512,
    .data = (uint8_t *)"u=1",
    .datalen = strlen("u=1"),
  };

  nghttp3_write_frame(&buf, &fr);

  for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  stream = nghttp3_conn_find_stream(conn, 512);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_PRIORITY_UPDATE_RECVED);
  assert_uint32(1, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);
  nghttp3_conn_del(conn);

  /* Receive too many PRIORITY_UPDATE frames */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ssize((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nghttp3_buf_reset(&buf);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_write_frame(&buf, &fr);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nconsumed =
      nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receive PRIORITY_UPDATE that exceeds max_concurrent_streams limit */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);
  nghttp3_conn_set_max_concurrent_streams(conn, 1);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
    .pri_elem_id = 4,
    .data = (uint8_t *)"u=2,i",
    .datalen = strlen("u=2,i"),
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_not_null(nghttp3_conn_find_stream(conn, 0));
  assert_null(nghttp3_conn_find_stream(conn, 4));
  assert_size(1, ==, conn->remote.bidi.num_streams);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_request_priority(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_frame fr;
  nghttp3_ssize nconsumed;
  uint8_t rawbuf[2048];
  nghttp3_buf buf;
  nghttp3_stream *stream;
  nghttp3_qpack_encoder qenc;
  static const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/"),         MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),   MAKE_NV(":method", "GET"),
    MAKE_NV("priority", "u=5, i"),
  };
  static const nghttp3_nv badpri_nva[] = {
    MAKE_NV(":path", "/"),         MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),   MAKE_NV(":method", "GET"),
    MAKE_NV("priority", "u=5, i"), MAKE_NV("priority", "i, u=x"),
  };
  static const nghttp3_nv toolongpri_nva[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV("priority", "u=5, i, a"),
  };

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Priority in request */
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_uint32(5, ==, stream->node.pri.urgency);
  assert_uint8(1, ==, stream->node.pri.inc);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Bad priority in request */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)badpri_nva,
    .nvlen = nghttp3_arraylen(badpri_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_uint32(NGHTTP3_DEFAULT_URGENCY, ==, stream->node.pri.urgency);
  assert_uint8(1, ==, stream->node.pri.inc);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Too long priority in request */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nghttp3_buf_reset(&buf);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)toolongpri_nva,
    .nvlen = nghttp3_arraylen(toolongpri_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_uint32(NGHTTP3_DEFAULT_URGENCY, ==, stream->node.pri.urgency);
  assert_uint8(0, ==, stream->node.pri.inc);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_set_stream_priority(void) {
  nghttp3_conn *conn;
  int rv;
  nghttp3_pri pri;
  nghttp3_stream *stream;

  /* Update stream priority by client */
  setup_default_client(&conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  pri.urgency = 2;
  pri.inc = 1;

#define NGHTTP3_PRI_DATA "u=2,i"
  rv = nghttp3_conn_set_client_stream_priority(
    conn, 0, (const uint8_t *)NGHTTP3_PRI_DATA, strlen(NGHTTP3_PRI_DATA));

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_memn_equal(NGHTTP3_PRI_DATA, nghttp3_strlen_lit(NGHTTP3_PRI_DATA),
                    stream->tx.pri.data, stream->tx.pri.datalen);

#undef NGHTTP3_PRI_DATA

  nghttp3_conn_del(conn);

  /* Updating priority of stream which does not exist is an error */
  setup_default_client(&conn);

  pri.urgency = 2;
  pri.inc = 1;

#define NGHTTP3_PRI_DATA "u=2,i"
  rv = nghttp3_conn_set_client_stream_priority(
    conn, 0, (const uint8_t *)NGHTTP3_PRI_DATA, strlen(NGHTTP3_PRI_DATA));
#undef NGHTTP3_PRI_DATA

  assert_int(NGHTTP3_ERR_STREAM_NOT_FOUND, ==, rv);

  nghttp3_conn_del(conn);

  /* Update stream priority by server */
  setup_default_server(&conn);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  pri.urgency = 4;
  pri.inc = 0;

  rv = nghttp3_conn_set_server_stream_priority(conn, 0, &pri);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_SERVER_PRIORITY_SET);
  assert_true(nghttp3_pri_eq(&pri, &stream->node.pri));

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_shutdown_stream_read(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .deferred_consume = deferred_consume,
  };
  nghttp3_settings settings;
  nghttp3_qpack_encoder qenc;
  int rv;
  nghttp3_buf ebuf;
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_ssize sconsumed;
  size_t consumed_total;
  userdata ud;
  size_t indatalen;
  conn_options opts;

  nghttp3_settings_default(&settings);
  settings.qpack_max_dtable_capacity = 4096;
  settings.qpack_blocked_streams = 100;

  /* Shutting down read-side stream when a stream is blocked by QPACK
     dependency. */
  nghttp3_buf_init(&ebuf);
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  indatalen = nghttp3_buf_len(&buf);

  ud.deferred_consume_cb.consumed_total = 0;
  consumed_total = 0;
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);

  consumed_total += (size_t)sconsumed;

  rv = nghttp3_conn_shutdown_stream_read(conn, 0);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_buf_len(&conn->qdec.dbuf));
  assert_size(1, ==, nghttp3_pq_size(&conn->qpack_blocked_streams));
  assert_size(1, ==, conn->qpack_blocked_streams_cancelled);

  /* Reading further stream data is discarded. */
  nghttp3_buf_reset(&buf);
  *buf.pos = 0;
  ++buf.last;

  ++indatalen;

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff(1, ==, sconsumed);

  consumed_total += (size_t)sconsumed;

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_QPACK_ENCODER);

  sconsumed = nghttp3_conn_read_stream2(conn, 7, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(
    conn, 7, ebuf.pos, nghttp3_buf_len(&ebuf), /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&ebuf), ==, sconsumed);
  /* Make sure that Section Acknowledgement is not written. */
  assert_size(1, ==, nghttp3_buf_len(&conn->qdec.dbuf));
  assert_size(indatalen, ==,
              consumed_total + ud.deferred_consume_cb.consumed_total);
  assert_true(nghttp3_pq_empty(&conn->qpack_blocked_streams));
  assert_size(0, ==, conn->qpack_blocked_streams_cancelled);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);

  /* Shutting down read-side stream when a stream is blocked by QPACK
     dependency lets a remote endpoint block another stream. */
  settings.qpack_blocked_streams = 1;

  nghttp3_buf_init(&ebuf);
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_qpack_encoder_init(&qenc, settings.qpack_max_dtable_capacity,
                             NGHTTP3_TEST_MAP_SEED, mem);
  nghttp3_qpack_encoder_set_max_blocked_streams(&qenc,
                                                settings.qpack_blocked_streams);
  nghttp3_qpack_encoder_set_max_dtable_capacity(
    &qenc, settings.qpack_max_dtable_capacity);

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_submit_request(conn, 4, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_nva,
    .nvlen = nghttp3_arraylen(resp_nva),
  };

  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 0, &fr);

  ud.deferred_consume_cb.consumed_total = 0;
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);
  assert_size(1, ==, nghttp3_pq_size(&conn->qpack_blocked_streams));
  assert_size(0, ==, conn->qpack_blocked_streams_cancelled);

  consumed_total = (size_t)sconsumed;

  rv = nghttp3_conn_shutdown_stream_read(conn, 0);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_buf_len(&conn->qdec.dbuf));
  assert_size(1, ==, nghttp3_pq_size(&conn->qpack_blocked_streams));
  assert_size(1, ==, conn->qpack_blocked_streams_cancelled);

  /* Remote endpoint reads Stream Cancellation, and is allowed to
     block another stream. */
  sconsumed = nghttp3_qpack_encoder_read_decoder(
    &qenc, conn->qdec.dbuf.pos, nghttp3_buf_len(&conn->qdec.dbuf));

  assert_ptrdiff(1, ==, sconsumed);

  indatalen = nghttp3_buf_len(&buf);

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack_dyn(&buf, &ebuf, &qenc, 4, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, sconsumed);
  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), !=, sconsumed);
  assert_size(2, ==, nghttp3_pq_size(&conn->qpack_blocked_streams));
  assert_size(1, ==, conn->qpack_blocked_streams_cancelled);

  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);
  assert_size(1, ==, nghttp3_pq_size(&conn->qpack_blocked_streams));
  assert_size(0, ==, conn->qpack_blocked_streams_cancelled);
  assert_size(indatalen, ==,
              consumed_total + ud.deferred_consume_cb.consumed_total);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_buf_free(&ebuf, mem);
}

void test_nghttp3_conn_stream_data_overflow(void) {
#if SIZE_MAX > UINT32_MAX
  nghttp3_conn *conn;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int rv;
  int64_t stream_id;
  nghttp3_data_reader dr;
  int fin;

  /* Specify NGHTTP3_MAX_VARINT + 1 bytes data in
     nghttp3_read_data_callback. */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  dr.read_data = stream_data_overflow_read_data;

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  /* Write request stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(NGHTTP3_ERR_STREAM_DATA_OVERFLOW, ==, sveccnt);

  nghttp3_conn_del(conn);

  /* nghttp3_stream_outq_add detects stream data overflow */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  dr.read_data = stream_data_almost_overflow_read_data;

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  /* Write request stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(NGHTTP3_ERR_STREAM_DATA_OVERFLOW, ==, sveccnt);

  nghttp3_conn_del(conn);
#endif /* SIZE_MAX > UINT32_MAX */
}

void test_nghttp3_conn_get_frame_payload_left(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_settings_entry ents[3];
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_qpack_encoder qenc;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Control stream */
  setup_default_server(&conn);

  assert_uint64(0, ==, nghttp3_conn_get_frame_payload_left2(conn, 2));

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_MAX_FIELD_SECTION_SIZE,
    .value = 1000000009,
  };
  ents[1] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 1000000007,
  };
  ents[2] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
    .value = 1000000001,
  };

  nghttp3_write_frame(&buf, &fr);

  assert_size(18, ==, nghttp3_buf_len(&buf));

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, 3, /* fin = */ 0, 0);

  assert_ptrdiff(3, ==, nconsumed);
  assert_uint64(nghttp3_buf_len(&buf) - 3, ==,
                nghttp3_conn_get_frame_payload_left2(conn, 2));

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos + 3, 14, /* fin = */ 0, 0);

  assert_ptrdiff(14, ==, nconsumed);
  assert_uint64(nghttp3_buf_len(&buf) - 17, ==,
                nghttp3_conn_get_frame_payload_left2(conn, 2));

  nconsumed =
    nghttp3_conn_read_stream2(conn, 2, buf.pos + 17, 1, /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);
  assert_uint64(0, ==, nghttp3_conn_get_frame_payload_left2(conn, 2));

  nghttp3_conn_del(conn);

  /* Client bidi stream */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  assert_uint64(0, ==, nghttp3_conn_get_frame_payload_left2(conn, 0));

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, 1, /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);
  assert_uint64(0, ==, nghttp3_conn_get_frame_payload_left2(conn, 0));

  nconsumed =
    nghttp3_conn_read_stream2(conn, 0, buf.pos + 1, 1, /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);
  assert_uint64(nghttp3_buf_len(&buf) - 2, ==,
                nghttp3_conn_get_frame_payload_left2(conn, 0));

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_update_ack_offset(void) {
  nghttp3_conn *conn;
  static const nghttp3_callbacks callbacks = {
    .acked_stream_data = acked_stream_data,
  };
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int rv;
  int64_t stream_id;
  uint64_t len;
  nghttp3_stream *stream;
  userdata ud = {0};
  nghttp3_data_reader dr;
  int fin;
  uint64_t ack_offset;
  conn_options opts;

  ud.data.left = 2000;
  ud.data.step = 1333;

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  dr.read_data = step_read_data;
  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &dr, NULL);

  assert_int(0, ==, rv);

  /* This will write request stream */
  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);

  len = nghttp3_vec_len(vec, (size_t)sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, 0, (size_t)len);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  ack_offset = 100;

  rv = nghttp3_conn_update_ack_offset(conn, 0, ack_offset);

  assert_int(0, ==, rv);
  assert_uint64(ack_offset, ==, stream->ack_offset);

  ack_offset = len;

  rv = nghttp3_conn_update_ack_offset(conn, 0, ack_offset);

  assert_int(0, ==, rv);
  assert_size(0, ==, nghttp3_ringbuf_len(&stream->outq));
  assert_size(0, ==, nghttp3_ringbuf_len(&stream->chunks));
  assert_size(0, ==, stream->outq_idx);
  assert_uint64(ack_offset, ==, stream->ack_offset);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);

  len = nghttp3_vec_len(vec, (size_t)sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, 0, (size_t)len);

  assert_int(0, ==, rv);

  /* Make sure that we do not call acked_data with 0 length for an
     alien buffer. */
  ack_offset += vec[0].len;

  ud.ack.ncalled = 0;

  rv = nghttp3_conn_update_ack_offset(conn, 0, ack_offset);

  assert_int(0, ==, rv);
  assert_size(0, ==, ud.ack.ncalled);

  /* Check with the same offset. */
  rv = nghttp3_conn_update_ack_offset(conn, 0, ack_offset);

  assert_int(0, ==, rv);
  assert_size(0, ==, ud.ack.ncalled);

  /* Calling the function with smaller offset is an error. */
  rv = nghttp3_conn_update_ack_offset(conn, 0, ack_offset - 1);

  assert_int(NGHTTP3_ERR_INVALID_ARGUMENT, ==, rv);
  assert_uint64(ack_offset, ==, stream->ack_offset);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_set_client_stream_priority(void) {
  nghttp3_conn *conn;
  static const uint8_t prihd[] = "u=0";
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  nghttp3_ssize nread;
  nghttp3_frame_priority_update fr;
  int fin;
  int rv;

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_set_client_stream_priority(conn, 0, prihd,
                                               nghttp3_strlen_lit(prihd));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(2, ==, stream_id);

  nread = nghttp3_decode_priority_update_frame(&fr, vec, (size_t)sveccnt);

  assert_ptrdiff((nghttp3_ssize)nghttp3_vec_len(vec, (size_t)sveccnt), ==,
                 nread);
  assert_uint64(NGHTTP3_FRAME_PRIORITY_UPDATE, ==, fr.type);
  assert_memn_equal(prihd, nghttp3_strlen_lit(prihd), fr.data, fr.datalen);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_rx_http_state(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  static const nghttp3_nv req_connect_nva[] = {
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":authority", "localhost:4433"),
  };
  static const nghttp3_nv trailer_nva[] = {
    MAKE_NV("alpha", "bravo"),
  };
  nghttp3_conn *conn;
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_ssize sconsumed;
  nghttp3_qpack_encoder qenc;
  nghttp3_frame fr;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  nghttp3_stream *stream;
  int64_t stream_id;
  int fin;
  int rv;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Server receives DATA before HEADERS */
  setup_default_server(&conn);

  nghttp3_write_frame_data(&buf, 7);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);

  /* Server receives fin without completing HEADERS */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_server(&conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed =
    nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf) - 1,
                              /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 1, ==, sconsumed);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, NULL, 0,
                                        /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, sconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Client sends CONNECT request, and gets non-2xx response with
     trailers. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(
    conn, 0, req_connect_nva, nghttp3_arraylen(req_connect_nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trailer_nva,
    .nvlen = nghttp3_arraylen(trailer_nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_RESP_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Client sends CONNECT request, and gets non-2xx response with data
     and trailers. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(
    conn, 0, req_connect_nva, nghttp3_arraylen(req_connect_nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_data(&buf, 10);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(1 + 1, ==, sconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trailer_nva,
    .nvlen = nghttp3_arraylen(trailer_nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_RESP_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Server receives headers, data, and then trailers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_server(&conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 11);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 11, ==, sconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trailer_nva,
    .nvlen = nghttp3_arraylen(trailer_nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_REQ_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Client receives headers and fin. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_RESP_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Client receives DATA before HEADERS. */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_write_frame_data(&buf, 119);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, sconsumed);

  nghttp3_conn_del(conn);

  /* Client receives headers, data, and then trailers. */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)resp_not_found_nva,
    .nvlen = nghttp3_arraylen(resp_not_found_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 73);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 73, ==, sconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)trailer_nva,
    .nvlen = nghttp3_arraylen(trailer_nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_RESP_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);

  /* Server receives empty headers */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
  };

  buf.last = nghttp3_frame_write_hd(buf.last, fr.hd.type, 0);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_MALFORMED_HTTP_MESSAGING, ==, sconsumed);

  nghttp3_conn_del(conn);

  /* Server receives headers, data, and then empty trailers */
  nghttp3_buf_reset(&buf);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  setup_default_server(&conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  nghttp3_write_frame_data(&buf, 999);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf) - 999, ==, sconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
  };

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_frame_write_hd(buf.last, fr.hd.type, 0);

  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_enum(nghttp3_stream_http_state, NGHTTP3_HTTP_STATE_REQ_END, ==,
              stream->rx.hstate);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_push(void) {
  nghttp3_conn *conn;
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_stream *stream;
  static const nghttp3_frame fr = {
    .settings.type = NGHTTP3_FRAME_SETTINGS,
  };
  int fin;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int rv;
  int64_t stream_id;
  size_t i;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* MAX_PUSH_ID from client is ignored. */
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64));
  buf.last = nghttp3_put_uvarint(buf.last, 64);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Receive MAX_PUSH_ID frame in 1 byte at a time. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64));
  buf.last = nghttp3_put_uvarint(buf.last, 64);

  for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  stream = nghttp3_conn_find_stream(conn, 2);

  assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Receiving smaller MAX_PUSH_ID from client is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64));
  buf.last = nghttp3_put_uvarint(buf.last, 64);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(63));
  buf.last = nghttp3_put_uvarint(buf.last, 63);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_ID_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving invalid MAX_PUSH_ID from client is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving MAX_PUSH_ID with extra bytes after Push ID from client
     is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64) + 1);
  buf.last = nghttp3_put_uvarint(buf.last, 64);
  *buf.last++ = 0;

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);
  assert_uint64(0, ==, conn->local.uni.max_pushes);

  nghttp3_conn_del(conn);

  /* Receiving MAX_PUSH_ID from server is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64));
  buf.last = nghttp3_put_uvarint(buf.last, 64);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving invalid CANCEL_PUSH from client is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  nghttp3_write_frame(&buf, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_CANCEL_PUSH);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(0));
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving PUSH_PROMISE from server is treated as error. */
  nghttp3_buf_reset(&buf);
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_PUSH_PROMISE);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(107));

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_UNEXPECTED, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving too many MAX_PUSH_ID with the same maximum value from
     client is suspicious */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  conn_read_control_stream(conn, 2, &fr);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(64));
  buf.last = nghttp3_put_uvarint(buf.last, 64);

  /* The first MAX_PUSH_ID is not counted toward glitch counter. */
  for (i = 0; i < conn->local.settings.glitch_ratelim_burst + 1; ++i) {
    nconsumed =
      nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);

  /* Receiving too many MAX_PUSH_ID with the increasing maximum value
     from client is suspicious */
  nghttp3_buf_reset(&buf);
  setup_default_server(&conn);

  conn_read_control_stream(conn, 2, &fr);

  /* The first MAX_PUSH_ID is not counted toward glitch counter. */
  for (i = 0; i < conn->local.settings.glitch_ratelim_burst + 1; ++i) {
    nghttp3_buf_reset(&buf);

    buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
    buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(i));
    buf.last = nghttp3_put_uvarint(buf.last, i);

    nconsumed =
      nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);
  assert_uint64(i, ==, conn->local.uni.max_pushes);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_MAX_PUSH_ID);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(i));
  buf.last = nghttp3_put_uvarint(buf.last, i);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_recv_origin(void) {
  nghttp3_conn *conn;
  static const nghttp3_frame settings = {
    .settings.type = NGHTTP3_FRAME_SETTINGS,
  };
  nghttp3_frame fr = {
    .origin.type = NGHTTP3_FRAME_ORIGIN,
  };
  uint8_t rawbuf[80 * 1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_stream *stream;
  size_t i;
  nghttp3_callbacks callbacks;
  conn_options opts;
  userdata ud = {0};

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  callbacks = (nghttp3_callbacks){
    .recv_origin = recv_origin,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  {
    /* Receive ORIGIN frame */
    static const uint8_t origin_list[] = "\x0\x13"
                                         "https://example.com"
                                         "\x0\x17"
                                         "https://www.example.com"
                                         "\x0\x18"
                                         "https://www2.example.com";
    static const nghttp3_vec expected[] = {
      {
        .base = (uint8_t *)"https://example.com",
        .len = 0x13,
      },
      {
        .base = (uint8_t *)"https://www.example.com",
        .len = 0x17,
      },
      {
        .base = (uint8_t *)"https://www2.example.com",
        .len = 0x18,
      },
    };

    ud.recv_origin_cb.origin_list = expected;
    ud.recv_origin_cb.origin_listlen = nghttp3_arraylen(expected);
    ud.recv_origin_cb.offset = 0;

    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);

    /* Receive ORIGIN frame when callback is not set */
    nghttp3_buf_reset(&buf);
    setup_default_client(&conn);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);

    /* Feed frame 1 byte at at time */
    nghttp3_buf_reset(&buf);
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    ud.recv_origin_cb.origin_list = expected;
    ud.recv_origin_cb.origin_listlen = nghttp3_arraylen(expected);
    ud.recv_origin_cb.offset = 0;

    for (i = 0; i < nghttp3_buf_len(&buf); ++i) {
      nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos + i, 1,
                                            /* fin = */ 0, 0);

      assert_ptrdiff(1, ==, nconsumed);
    }

    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);

    /* Check boundaries */
    for (i = 0; i <= nghttp3_strlen_lit(origin_list); ++i) {
      nghttp3_buf_reset(&buf);
      setup_default_client_with_options(&conn, opts);
      conn_read_control_stream(conn, 3, &settings);

      fr.origin.origin_list.base = (uint8_t *)origin_list;
      fr.origin.origin_list.len = i;

      nghttp3_write_frame(&buf, &fr);

      ud.recv_origin_cb.origin_list = expected;

      switch (i) {
      case 0:
        ud.recv_origin_cb.origin_listlen = 0;
        break;
      case 2 + 0x13:
        ud.recv_origin_cb.origin_listlen = 1;
        break;
      case 2 + 0x13 + 2 + 0x17:
        ud.recv_origin_cb.origin_listlen = 2;
        break;
      case nghttp3_strlen_lit(origin_list):
        ud.recv_origin_cb.origin_listlen = 3;
        break;
      }

      ud.recv_origin_cb.offset = 0;

      nconsumed = nghttp3_conn_read_stream2(
        conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

      if (i == 0 || i == 2 + 0x13 || i == 2 + 0x13 + 2 + 0x17 ||
          i == nghttp3_strlen_lit(origin_list)) {
        assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

        stream = nghttp3_conn_find_stream(conn, 3);

        assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==,
                   stream->rstate.state);
        assert_size(ud.recv_origin_cb.origin_listlen, ==,
                    ud.recv_origin_cb.offset);
      } else {
        assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);
      }

      nghttp3_conn_del(conn);
    }

    /* Receive ORIGIN at exact boundary, and then receive the rest. */
    nghttp3_buf_reset(&buf);
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    ud.recv_origin_cb.origin_list = expected;
    ud.recv_origin_cb.origin_listlen = nghttp3_arraylen(expected);
    ud.recv_origin_cb.offset = 0;

    nconsumed = nghttp3_conn_read_stream2(
      conn, 3, buf.pos, /* frame header = */ 3 + 2 + 0x13, /* fin = */ 0, 0);

    assert_ptrdiff(3 + 2 + 0x13, ==, nconsumed);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_ORIGIN_ORIGIN_LEN, ==,
               stream->rstate.state);

    buf.pos += nconsumed;

    nconsumed = nghttp3_conn_read_stream2(
      conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);
  }

  {
    /* Receive 0 length ASCII-ORIGIN */
    static const uint8_t origin_list[] = "\x0\x0";

    nghttp3_buf_reset(&buf);
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    ud.recv_origin_cb.origin_list = NULL;
    ud.recv_origin_cb.origin_listlen = 0;
    ud.recv_origin_cb.offset = 0;

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff(NGHTTP3_ERR_H3_FRAME_ERROR, ==, nconsumed);

    nghttp3_conn_del(conn);

    /* Error is not emitted if callback is not set */
    nghttp3_buf_reset(&buf);
    setup_default_client(&conn);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

    nghttp3_conn_del(conn);
  }

  {
    /* Maximum length ASCII-ORIGIN */
    uint8_t
      long_origin[sizeof(uint16_t) + UINT16_MAX + sizeof(uint16_t) + 0x13];
    nghttp3_vec expected[2];

    memset(long_origin, 'w', sizeof(long_origin));
    long_origin[0] = 0xFF;
    long_origin[1] = 0xFF;

    long_origin[sizeof(long_origin) - 2 - 0x13] = 0;
    long_origin[sizeof(long_origin) - 1 - 0x13] = 0x13;
    memcpy(&long_origin[sizeof(long_origin) - 0x13], "https://example.com",
           0x13);

    expected[0] = (nghttp3_vec){
      .base = &long_origin[2],
      .len = UINT16_MAX,
    };
    expected[1] = (nghttp3_vec){
      .base = (uint8_t *)"https://example.com",
      .len = 0x13,
    };

    nghttp3_buf_reset(&buf);
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = long_origin;
    fr.origin.origin_list.len = sizeof(long_origin);

    nghttp3_write_frame(&buf, &fr);

    ud.recv_origin_cb.origin_list = expected;
    ud.recv_origin_cb.origin_listlen = nghttp3_arraylen(expected);
    ud.recv_origin_cb.offset = 0;

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);

    stream = nghttp3_conn_find_stream(conn, 3);

    assert_int(NGHTTP3_CTRL_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

    nghttp3_conn_del(conn);
  }

  {
    /* Receive too many ORIGIN frames */
    static const uint8_t origin_list[] = "\x0\x13"
                                         "https://example.com";

    nghttp3_buf_reset(&buf);
    setup_default_client(&conn);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
      nconsumed = nghttp3_conn_read_stream2(
        conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

      assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
    }

    assert_uint64(0, ==, conn->glitch_rlim.tokens);

    nconsumed = nghttp3_conn_read_stream2(
      conn, 3, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

    nghttp3_conn_del(conn);
  }

  {
    /* Receive too many origins in a single ORIGIN frame */
    static const uint8_t origin_list[] = "\x0\x1"
                                         "a"
                                         "\x0\x1"
                                         "b"
                                         "\x0\x1"
                                         "c";
    static const nghttp3_vec expected[] = {
      {
        .base = (uint8_t *)"a",
        .len = 1,
      },
      {
        .base = (uint8_t *)"b",
        .len = 1,
      },
    };
    nghttp3_settings local_settings;

    /* ORIGIN frame itself consumes 1 token, and then each origin
       consumes 1 token. */
    nghttp3_settings_default(&local_settings);
    local_settings.glitch_ratelim_burst = 3;
    opts.settings = &local_settings;

    nghttp3_buf_reset(&buf);
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    fr.origin.origin_list.base = (uint8_t *)origin_list;
    fr.origin.origin_list.len = nghttp3_strlen_lit(origin_list);

    nghttp3_write_frame(&buf, &fr);

    ud.recv_origin_cb.origin_list = expected;
    ud.recv_origin_cb.origin_listlen = nghttp3_arraylen(expected);
    ud.recv_origin_cb.offset = 0;

    nconsumed =
      nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                /* fin = */ 0, 0);

    assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);
    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);
    assert_uint64(0, ==, conn->glitch_rlim.tokens);

    nghttp3_conn_del(conn);

    /* The same frame is received in 1 byte at a time, which makes
       each ASCII-Origin buffered. */
    setup_default_client_with_options(&conn, opts);
    conn_read_control_stream(conn, 3, &settings);

    ud.recv_origin_cb.offset = 0;

    /* The last Origin-Len is completed by the second last byte. */
    for (i = 0; i < nghttp3_buf_len(&buf) - 2; ++i) {
      nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos + i, 1,
                                            /* fin = */ 0, 0);

      assert_ptrdiff(1, ==, nconsumed);
    }

    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);
    assert_uint64(0, ==, conn->glitch_rlim.tokens);

    nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);
    assert_size(ud.recv_origin_cb.origin_listlen, ==, ud.recv_origin_cb.offset);

    nghttp3_conn_del(conn);
  }
}

void test_nghttp3_conn_write_origin(void) {
  nghttp3_conn *conn;
  nghttp3_settings settings;
  static const uint8_t origins[] = "\x0\x13https://example.com";
  uint8_t long_origin[sizeof(uint16_t) + UINT16_MAX] = {0};
  nghttp3_vec origin_list;
  conn_options opts;
  nghttp3_ssize sveccnt;
  nghttp3_ssize nread;
  nghttp3_vec vec[2];
  nghttp3_settings_entry ents[16];
  nghttp3_frame fr;
  int64_t stream_id;
  int fin;

  long_origin[0] = 0xFF;
  long_origin[1] = 0xFF;

  /* Write ORIGIN frame */
  nghttp3_settings_default(&settings);
  origin_list.base = (uint8_t *)origins;
  origin_list.len = nghttp3_strlen_lit(origins);
  settings.origin_list = &origin_list;

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(3, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);
  assert_uint8(NGHTTP3_STREAM_TYPE_CONTROL, ==, vec[0].base[0]);

  ++vec[0].base;
  --vec[0].len;

  fr.settings.iv = ents;
  nread = nghttp3_decode_settings_frame(&fr.settings, vec, 1);

  vec[0].base += nread;
  vec[0].len -= (size_t)nread;

  nread = nghttp3_decode_origin_frame(&fr.origin, vec, 2);

  assert_ptrdiff((nghttp3_ssize)nghttp3_vec_len(vec, 2), ==, nread);
  assert_memn_equal(origins, nghttp3_strlen_lit(origins),
                    fr.origin.origin_list.base, fr.origin.origin_list.len);

  nghttp3_conn_del(conn);

  /* Write empty ORIGIN frame */
  nghttp3_settings_default(&settings);
  origin_list.base = NULL;
  origin_list.len = 0;
  settings.origin_list = &origin_list;

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(3, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_uint8(NGHTTP3_STREAM_TYPE_CONTROL, ==, vec[0].base[0]);

  ++vec[0].base;
  --vec[0].len;

  fr.settings.iv = ents;
  nread = nghttp3_decode_settings_frame(&fr.settings, vec, 1);

  assert_ptrdiff(0, <, nread);

  vec[0].base += nread;
  vec[0].len -= (size_t)nread;

  nread = nghttp3_decode_origin_frame(&fr.origin, vec, 1);

  assert_ptrdiff((nghttp3_ssize)nghttp3_vec_len(vec, 1), ==, nread);
  assert_size(0, ==, fr.origin.origin_list.len);

  nghttp3_conn_del(conn);

  /* Write long ORIGIN frame */
  nghttp3_settings_default(&settings);
  origin_list.base = long_origin;
  origin_list.len = sizeof(long_origin);
  settings.origin_list = &origin_list;

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(3, ==, stream_id);
  assert_ptrdiff(2, ==, sveccnt);
  assert_uint8(NGHTTP3_STREAM_TYPE_CONTROL, ==, vec[0].base[0]);

  ++vec[0].base;
  --vec[0].len;

  fr.settings.iv = ents;
  nread = nghttp3_decode_settings_frame(&fr.settings, vec, 1);

  assert_ptrdiff(0, <, nread);

  vec[0].base += nread;
  vec[0].len -= (size_t)nread;

  nread = nghttp3_decode_origin_frame(&fr.origin, vec, 2);

  assert_ptrdiff((nghttp3_ssize)nghttp3_vec_len(vec, 2), ==, nread);
  assert_memn_equal(long_origin, sizeof(long_origin),
                    fr.origin.origin_list.base, fr.origin.origin_list.len);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_recv_unknown_frame(void) {
  nghttp3_conn *conn;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  size_t i;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Receiving too many unknown frames on bidirectional stream */
  setup_default_server(&conn);

  /* unknown frame */
  buf.last = nghttp3_put_uvarint(buf.last, 1000000009);
  /* and its length */
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nconsumed = nghttp3_conn_read_stream2(
      conn, 0, buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_recv_invalid_field(void) {
  nghttp3_conn *conn;
  const nghttp3_mem *mem = nghttp3_mem_default();
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_frame fr;
  nghttp3_qpack_encoder qenc;
  nghttp3_ssize nconsumed;
  size_t i;
  static const nghttp3_nv reqnv[] = {
    MAKE_NV(":path", "/"),       MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"), MAKE_NV(":method", "GET"),
    MAKE_NV("foo", "\x01"),
  };

  /* Receiving too many invalid fields that are silently dropped */
  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)reqnv,
    .nvlen = nghttp3_arraylen(reqnv),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  setup_default_server(&conn);
  nghttp3_conn_set_max_client_streams_bidi(
    conn, conn->local.settings.glitch_ratelim_burst + 1);

  for (i = 0; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    nconsumed =
      nghttp3_conn_read_stream2(conn, (int64_t)(i << 2), buf.pos,
                                nghttp3_buf_len(&buf), /* fin = */ 1, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  nconsumed = nghttp3_conn_read_stream2(
    conn, (int64_t)(i << 2), buf.pos, nghttp3_buf_len(&buf), /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, nconsumed);

  nghttp3_conn_del(conn);
  nghttp3_qpack_encoder_free(&qenc);
}

void test_nghttp3_conn_get_stream_user_data(void) {
  nghttp3_conn *conn;
  int64_t stream_user_data = 0;
  int rv;

  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, &stream_user_data);

  assert_int(0, ==, rv);
  assert_ptr_equal(&stream_user_data,
                   nghttp3_conn_get_stream_user_data(conn, 0));

  rv = nghttp3_conn_set_stream_user_data(conn, 0, NULL);

  assert_int(0, ==, rv);
  assert_null(nghttp3_conn_get_stream_user_data(conn, 0));

  rv = nghttp3_conn_set_stream_user_data(conn, 0, &stream_user_data);

  assert_int(0, ==, rv);
  assert_ptr_equal(&stream_user_data,
                   nghttp3_conn_get_stream_user_data(conn, 0));

  assert_null(nghttp3_conn_get_stream_user_data(conn, 100));

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_is_stream_flushed(void) {
  nghttp3_conn *conn;
  userdata ud;
  conn_options opts;
  nghttp3_vec vec[16];
  int64_t stream_id;
  int fin;
  nghttp3_ssize sveccnt;
  int rv;
  static const nghttp3_nv trailer_nva[] = {
    MAKE_NV("digest", "foo"),
  };

  /* Without request body */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_add_write_offset(
    conn, 0, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(nghttp3_conn_is_stream_flushed(conn, 0));

  nghttp3_conn_del(conn);

  /* With request body */
  opts = (conn_options){
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &(nghttp3_data_reader){
                                     .read_data = step_read_data,
                                   },
                                   NULL);

  assert_int(0, ==, rv);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  ud.data.left = 2000;
  ud.data.step = 1200;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_add_write_offset(
    conn, 0, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(nghttp3_conn_is_stream_flushed(conn, 0));

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_add_write_offset(
    conn, 0, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(nghttp3_conn_is_stream_flushed(conn, 0));

  nghttp3_conn_del(conn);

  /* With trailers */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   &(nghttp3_data_reader){
                                     .read_data = empty_read_data,
                                   },
                                   NULL);

  assert_int(0, ==, rv);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_add_write_offset(
    conn, 0, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_submit_trailers(conn, 0, trailer_nva,
                                    nghttp3_arraylen(trailer_nva));

  assert_int(0, ==, rv);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);
  assert_false(nghttp3_conn_is_stream_flushed(conn, 0));

  rv = nghttp3_conn_add_write_offset(
    conn, 0, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(nghttp3_conn_is_stream_flushed(conn, 0));

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_close_stream(void) {
  nghttp3_callbacks callbacks;
  nghttp3_conn *conn;
  nghttp3_stream *stream;
  userdata ud;
  int rv;
  conn_options opts;

  /* stream_close2 callback */
  callbacks = (nghttp3_callbacks){
    .stream_close2 = stream_close2,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_INTERNAL_ERROR);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_uint32(NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET |
                  NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET,
                ==, ud.stream_close2.flags);
  assert_int64(0, ==, ud.stream_close2.stream_id);
  assert_uint64(NGHTTP3_H3_INTERNAL_ERROR, ==,
                ud.stream_close2.rx_app_error_code);
  assert_uint64(NGHTTP3_H3_INTERNAL_ERROR, ==,
                ud.stream_close2.tx_app_error_code);

  nghttp3_conn_del(conn);

  /* stream_close callback */
  callbacks = (nghttp3_callbacks){
    .stream_close = stream_close,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv = nghttp3_conn_close_stream(conn, 0, NGHTTP3_H3_INTERNAL_ERROR);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close.ncalled);
  assert_int64(0, ==, ud.stream_close.stream_id);
  assert_uint64(NGHTTP3_H3_INTERNAL_ERROR, ==, ud.stream_close.app_error_code);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_close_stream2(void) {
  nghttp3_callbacks callbacks;
  nghttp3_conn *conn;
  nghttp3_stream *stream;
  userdata ud;
  int rv;
  uint8_t rawbuf[16];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  conn_options opts;
  nghttp3_data_reader dr;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  int fin;
  size_t i;

  /* Stream closed without errors */
  callbacks = (nghttp3_callbacks){
    .stream_close2 = stream_close2,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv =
    nghttp3_conn_close_stream2(conn, NGHTTP3_STREAM_CLOSE_FLAG_NONE, 0, 1, 2);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_uint32(NGHTTP3_STREAM_CLOSE_FLAG_NONE, ==, ud.stream_close2.flags);
  assert_int64(0, ==, ud.stream_close2.stream_id);

  nghttp3_conn_del(conn);

  /* Stream closed with errors */
  callbacks = (nghttp3_callbacks){
    .stream_close2 = stream_close2,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv = nghttp3_conn_close_stream2(
    conn,
    NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET |
      NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET,
    0, NGHTTP3_H3_INTERNAL_ERROR, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_uint32(NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET |
                  NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET,
                ==, ud.stream_close2.flags);
  assert_int64(0, ==, ud.stream_close2.stream_id);
  assert_uint64(NGHTTP3_H3_INTERNAL_ERROR, ==,
                ud.stream_close2.rx_app_error_code);
  assert_uint64(NGHTTP3_H3_NO_ERROR, ==, ud.stream_close2.tx_app_error_code);

  nghttp3_conn_del(conn);

  /* stream_close callback without errors */
  callbacks = (nghttp3_callbacks){
    .stream_close = stream_close,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv =
    nghttp3_conn_close_stream2(conn, NGHTTP3_STREAM_CLOSE_FLAG_NONE, 0, 0, 0);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close.ncalled);
  assert_int64(0, ==, ud.stream_close.stream_id);
  assert_uint64(NGHTTP3_H3_NO_ERROR, ==, ud.stream_close.app_error_code);

  nghttp3_conn_del(conn);

  /* stream_close callback with errors */
  callbacks = (nghttp3_callbacks){
    .stream_close = stream_close,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){0};
  rv = nghttp3_conn_close_stream2(
    conn,
    NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET |
      NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET,
    0, NGHTTP3_H3_INTERNAL_ERROR, NGHTTP3_H3_NO_ERROR);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close.ncalled);
  assert_int64(0, ==, ud.stream_close.stream_id);
  assert_uint64(NGHTTP3_H3_INTERNAL_ERROR, ==, ud.stream_close.app_error_code);

  nghttp3_conn_del(conn);

  /* Resuming a stream from stream_close2 callback must not leave the
     stream, which is about to be deleted, in the scheduler. */
  callbacks = (nghttp3_callbacks){
    .stream_close2 = resume_stream_close2,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  rv = nghttp3_conn_create_stream(conn, &stream, 0);

  assert_int(0, ==, rv);

  ud = (userdata){
    .data.nblock = 1,
  };
  dr.read_data = block_then_step_read_data;
  rv = nghttp3_conn_submit_response(conn, 0, resp_nva,
                                    nghttp3_arraylen(resp_nva), &dr);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(0, ==, stream_id);
  assert_ptrdiff(1, ==, sveccnt);
  assert_false(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_READ_DATA_BLOCKED);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  rv =
    nghttp3_conn_close_stream2(conn, NGHTTP3_STREAM_CLOSE_FLAG_NONE, 0, 0, 0);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_int64(0, ==, ud.stream_close2.stream_id);
  assert_null(nghttp3_conn_find_stream(conn, 0));

  for (i = 0; i < NGHTTP3_URGENCY_LEVELS; ++i) {
    assert_true(nghttp3_pq_empty(&conn->sched[i].spq));
  }

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_int64(-1, ==, stream_id);
  assert_ptrdiff(0, ==, sveccnt);

  nghttp3_conn_del(conn);

  /* Remote unidirectional stream is closed before its stream type is
     fully read */
  callbacks = (nghttp3_callbacks){
    .stream_close2 = stream_close2,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .user_data = &ud,
  };

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  /* Unknown stream type which is encoded in 2 bytes */
  buf.last = nghttp3_put_uvarint(buf.last, 0x54);

  assert_size(2, ==, nghttp3_buf_len(&buf));

  setup_default_server_with_options(&conn, opts);

  /* Read the first byte only */
  nconsumed = nghttp3_conn_read_stream2(conn, 14, buf.pos, 1, /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_TYPE_IDENTIFIED);

  ud = (userdata){0};
  rv = nghttp3_conn_close_stream2(
    conn, NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET, 14,
    NGHTTP3_H3_NO_ERROR, 0);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);
  assert_int64(14, ==, ud.stream_close2.stream_id);
  assert_null(nghttp3_conn_find_stream(conn, 14));

  nghttp3_conn_del(conn);

  /* Remote control stream is closed */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  setup_default_server(&conn);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_close_stream2(
    conn, NGHTTP3_STREAM_CLOSE_FLAG_RX_APP_ERROR_CODE_SET, 2,
    NGHTTP3_H3_NO_ERROR, 0);

  assert_int(NGHTTP3_ERR_H3_CLOSED_CRITICAL_STREAM, ==, rv);

  nghttp3_conn_del(conn);

  /* Local control stream is closed */
  setup_default_server(&conn);

  rv = nghttp3_conn_close_stream2(
    conn, NGHTTP3_STREAM_CLOSE_FLAG_TX_APP_ERROR_CODE_SET, 3, 0,
    NGHTTP3_H3_NO_ERROR);

  assert_int(NGHTTP3_ERR_H3_CLOSED_CRITICAL_STREAM, ==, rv);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_max_field_section_size(void) {
  static const nghttp3_callbacks callbacks = {
    .stop_sending = stop_sending,
    .reset_stream = reset_stream,
  };
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_qpack_encoder qenc;
  uint8_t rawbuf[4096];
  nghttp3_buf buf;
  nghttp3_settings settings;
  conn_options opts;
  userdata ud;
  nghttp3_ssize sconsumed;
  nghttp3_frame fr;
  nghttp3_stream *stream;
  size_t i;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_settings_default(&settings);
  settings.max_field_section_size = 12 + 32;

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 1);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)req_nva,
    .nvlen = nghttp3_arraylen(req_nva),
  };

  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};
  sconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  assert_size(1, ==, ud.stop_sending_cb.ncalled);
  assert_int64(0, ==, ud.stop_sending_cb.stream_id);
  assert_uint64(NGHTTP3_H3_EXCESSIVE_LOAD, ==,
                ud.stop_sending_cb.app_error_code);
  assert_size(1, ==, ud.reset_stream_cb.ncalled);
  assert_int64(0, ==, ud.reset_stream_cb.stream_id);
  assert_uint64(NGHTTP3_H3_EXCESSIVE_LOAD, ==,
                ud.stop_sending_cb.app_error_code);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);
  assert_uint64(conn->local.settings.glitch_ratelim_burst - 1, ==,
                conn->glitch_rlim.tokens);

  /* Receiving too many field sections that exceed the limit */
  nghttp3_conn_set_max_client_streams_bidi(
    conn, conn->local.settings.glitch_ratelim_burst + 1);

  for (i = 1; i < conn->local.settings.glitch_ratelim_burst; ++i) {
    sconsumed = nghttp3_conn_read_stream2(
      conn, (int64_t)(i * 4), buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

    assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, sconsumed);
  }

  assert_uint64(0, ==, conn->glitch_rlim.tokens);

  sconsumed = nghttp3_conn_read_stream2(
    conn, (int64_t)(i * 4), buf.pos, nghttp3_buf_len(&buf), /* fin = */ 0, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_EXCESSIVE_LOAD, ==, sconsumed);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_qpack_encoder_stream_limit(void) {
  nghttp3_conn *conn;
  nghttp3_frame fr;
  nghttp3_settings_entry ents[1];
  uint8_t value[256];
  const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    {
      .name = (uint8_t *)"nonce",
      .value = value,
      .namelen = strlen("nonce"),
      .valuelen = sizeof(value),
      .flags = NGHTTP3_NV_FLAG_TRY_INDEX,
    },
  };
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  nghttp3_stream *qenc_stream;
  int64_t stream_id;
  int64_t next_stream_id = 0;
  uint64_t len;
  int fin;
  int rv;
  size_t i;
  nghttp3_settings settings;
  conn_options opts;

  /* A remote endpoint does not give flow control credit to QPACK
     encoder stream. */
  nghttp3_settings_default(&settings);
  settings.qpack_encoder_max_dtable_capacity = 65536;

  opts = (conn_options){
    .settings = &settings,
  };

  setup_default_client_with_options(&conn, opts);
  conn_write_initial_streams(conn);

  qenc_stream = conn->tx.qenc;

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 1,
    .iv = ents,
  };
  ents[0] = (nghttp3_settings_entry){
    .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
    .value = 65536,
  };

  conn_read_control_stream(conn, 3, &fr);

  nghttp3_conn_block_stream(conn, qenc_stream->node.id);

  for (i = 0; i < 1000; ++i, next_stream_id += 4) {
    /* Each request carries a field which is not in the dynamic table
       yet. */
    memset(value, 0, sizeof(value));
    memcpy(value, &i, sizeof(i));

    rv = nghttp3_conn_submit_request(conn, next_stream_id, nva,
                                     nghttp3_arraylen(nva), NULL, NULL);

    assert_int(0, ==, rv);

    for (;;) {
      sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                           nghttp3_arraylen(vec));

      assert_ptrdiff(0, <=, sveccnt);

      if (sveccnt == 0 && stream_id == -1) {
        break;
      }

      assert_int64(next_stream_id, ==, stream_id);

      len = nghttp3_vec_len(vec, (size_t)sveccnt);
      rv = nghttp3_conn_add_write_offset(conn, stream_id, (size_t)len);

      assert_int(0, ==, rv);

      rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

      assert_int(0, ==, rv);
    }

    assert_uint64(NGHTTP3_MAX_QENC_UNACKED_BYTES + sizeof(value) + 32, >,
                  qenc_stream->tx.offset - qenc_stream->ack_offset);
  }

  assert_uint64(NGHTTP3_MAX_QENC_UNACKED_BYTES, <=,
                qenc_stream->tx.offset - qenc_stream->ack_offset);
  assert_uint64(qenc_stream->tx.offset - qenc_stream->ack_offset, ==,
                qenc_stream->unsent_bytes);

  /* The remote endpoint gives flow control credit, but does not
     acknowledge data. */
  rv = nghttp3_conn_unblock_stream(conn, qenc_stream->node.id);

  assert_int(0, ==, rv);

  for (;;) {
    sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                         nghttp3_arraylen(vec));

    assert_ptrdiff(0, <=, sveccnt);

    if (sveccnt == 0) {
      break;
    }

    assert_int64(qenc_stream->node.id, ==, stream_id);

    rv = nghttp3_conn_add_write_offset(
      conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

    assert_int(0, ==, rv);
  }

  assert_uint64(0, ==, qenc_stream->unsent_bytes);

  len = qenc_stream->tx.offset;

  assert_uint64(NGHTTP3_MAX_QENC_UNACKED_BYTES, <=,
                len - qenc_stream->ack_offset);

  memset(value, 0xff, sizeof(value));

  rv = nghttp3_conn_submit_request(conn, next_stream_id, nva,
                                   nghttp3_arraylen(nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(next_stream_id, ==, stream_id);
  assert_uint64(len, ==, qenc_stream->tx.offset);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  next_stream_id += 4;

  /* Insertion resumes when the remote endpoint acknowledges data. */
  rv = nghttp3_conn_update_ack_offset(conn, qenc_stream->node.id, len);

  assert_int(0, ==, rv);
  assert_size(0, ==, nghttp3_ringbuf_len(&qenc_stream->outq));

  rv = nghttp3_conn_submit_request(conn, next_stream_id, nva,
                                   nghttp3_arraylen(nva), NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(qenc_stream->node.id, ==, stream_id);
  assert_uint64(len, <, qenc_stream->tx.offset);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_qenc_blocked_stream(void) {
  nghttp3_conn *conn;
  int rv;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  int fin;
  static const nghttp3_settings_entry ents[] = {
    {
      .id = NGHTTP3_SETTINGS_ID_QPACK_MAX_TABLE_CAPACITY,
      .value = 4096,
    },
    {
      .id = NGHTTP3_SETTINGS_ID_QPACK_BLOCKED_STREAMS,
      .value = 100,
    },
  };
  static const nghttp3_frame settings_fr = {
    .settings =
      {
        .type = NGHTTP3_FRAME_SETTINGS,
        .niv = nghttp3_arraylen(ents),
        .iv = (nghttp3_settings_entry *)ents,
      },
  };
  static const nghttp3_nv another_req_nva[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "www.example.com"),
    MAKE_NV(":path", "/"),
  };
  static const nghttp3_nv nva1[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":path", "/"),
    MAKE_NV("referer", "https://www.example.com"),
  };
  static const nghttp3_nv nva2[] = {
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "GET"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":path", "/"),
  };
  nghttp3_stream *stream;
  uint64_t qenc_first_block_offset;

  /* Streams that depend on QPACK encoder stream is blocked if the
     required QPACK endcoder data is not written yet. */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);
  conn_read_control_stream(conn, 3, &settings_fr);

  rv = nghttp3_conn_submit_request(conn, 0, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  /* This does not add new dynamic table entries, but references the
     same entries added by the first requet. */
  rv = nghttp3_conn_submit_request(conn, 4, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  /* This adds new dynamic table entries and requires further QPACK
     stream offset */
  rv = nghttp3_conn_submit_request(
    conn, 8, another_req_nva, nghttp3_arraylen(another_req_nva), NULL, NULL);

  assert_int(0, ==, rv);

  /* Stream 12 refers to the same encoder reference created by stream
     0. */
  rv = nghttp3_conn_submit_request(conn, 12, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(6, ==, stream_id);
  assert_uint64(0, <, conn->tx.qenc->tx.offset);

  nghttp3_conn_block_stream(conn, stream_id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(0, <, stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  qenc_first_block_offset = stream->tx.qpack.required_qenc_write_offset;

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(qenc_first_block_offset, ==,
                stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 8);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(conn->tx.qenc->tx.offset, ==,
                stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 12);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(qenc_first_block_offset, ==,
                stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  nghttp3_conn_unblock_stream(conn, conn->tx.qenc->node.id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(6, ==, stream_id);
  assert_uint64(qenc_first_block_offset, <,
                nghttp3_vec_len(vec, (size_t)sveccnt));

  rv = nghttp3_conn_add_write_offset(conn, stream_id,
                                     (size_t)qenc_first_block_offset - 1);

  assert_int(0, ==, rv);

  nghttp3_conn_block_stream(conn, conn->tx.qenc->node.id);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, ==, stream->qenc_blocked_pe.index);
  assert_true(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, ==, stream->qenc_blocked_pe.index);
  assert_true(nghttp3_tnode_is_scheduled(&stream->node));

  /* Stream 8 is still blocked */
  stream = nghttp3_conn_find_stream(conn, 8);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 12);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, ==, stream->qenc_blocked_pe.index);
  assert_true(nghttp3_tnode_is_scheduled(&stream->node));

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(4, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(12, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  nghttp3_conn_del(conn);

  /* Verify that boundary is checked per field, not block */
  setup_default_client(&conn);
  conn_write_initial_streams(conn);
  conn_read_control_stream(conn, 3, &settings_fr);

  rv = nghttp3_conn_submit_request(conn, 0, nva1, nghttp3_arraylen(nva1), NULL,
                                   NULL);

  assert_int(0, ==, rv);

  /* This refers to the 1 field that the stream 0 is added to the
     dynamic table, thus its qenc stream offset is smaller than stream
     0. */
  rv = nghttp3_conn_submit_request(conn, 4, nva2, nghttp3_arraylen(nva2), NULL,
                                   NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(6, ==, stream_id);
  assert_uint64(0, <, conn->tx.qenc->tx.offset);

  nghttp3_conn_block_stream(conn, stream_id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(conn->tx.qenc->tx.offset, ==,
                stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_uint64(conn->tx.qenc->tx.offset, >,
                stream->tx.qpack.required_qenc_write_offset);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  nghttp3_conn_unblock_stream(conn, conn->tx.qenc->node.id);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(conn->tx.qenc->node.id, ==, stream_id);
  assert_uint64(conn->tx.qenc->tx.offset, ==,
                nghttp3_vec_len(vec, (size_t)sveccnt) + 1);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)stream->tx.qpack.required_qenc_write_offset);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, !=, stream->qenc_blocked_pe.index);
  assert_false(nghttp3_tnode_is_scheduled(&stream->node));

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_size(NGHTTP3_PQ_BAD_INDEX, ==, stream->qenc_blocked_pe.index);
  assert_true(nghttp3_tnode_is_scheduled(&stream->node));

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_writev_stream_read_blocked(void) {
  nghttp3_conn *conn;
  nghttp3_stream *stream;
  int rv;
  nghttp3_vec vec[256];
  int fin;
  int64_t stream_id;
  nghttp3_ssize sveccnt;
  nghttp3_data_reader dr;
  userdata ud = {0};
  conn_options opts;
  int64_t resume_stream_ids[] = {4, 0};

  /* A stream that gets blocked by read_data callback does not hide
     the other stream that has data to send. */
  opts = (conn_options){
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  conn_write_initial_streams(conn);
  conn->remote.bidi.max_client_streams = 2;

  nghttp3_conn_create_stream(conn, &stream, 0);
  nghttp3_conn_create_stream(conn, &stream, 4);

  ud.data.nblock = 2;
  dr.read_data = block_then_step_read_data;
  rv = nghttp3_conn_submit_response(conn, 0, resp_nva,
                                    nghttp3_arraylen(resp_nva), &dr);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);
  assert_size(1, ==, ud.data.nblock);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_submit_response(conn, 4, resp_nva,
                                    nghttp3_arraylen(resp_nva), NULL);

  assert_int(0, ==, rv);

  /* Stream 0 is scheduled before stream 4, but it still has no data
     to send. */
  rv = nghttp3_conn_resume_stream(conn, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(4, ==, stream_id);
  assert_true(fin);
  assert_size(0, ==, ud.data.nblock);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
  assert_int64(-1, ==, stream_id);
  assert_false(fin);

  rv = nghttp3_conn_resume_stream(conn, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);

  nghttp3_conn_del(conn);

  /* Streams that have no data to send, and are scheduled again by
     read_data callback of the other stream do not make
     nghttp3_conn_writev_stream spin. */
  setup_default_server(&conn);
  conn_write_initial_streams(conn);
  conn->remote.bidi.max_client_streams = 2;

  nghttp3_conn_create_stream(conn, &stream, 0);
  stream->user_data = &resume_stream_ids[0];

  nghttp3_conn_create_stream(conn, &stream, 4);
  stream->user_data = &resume_stream_ids[1];

  dr.read_data = resume_stream_then_block_read_data;
  rv = nghttp3_conn_submit_response(conn, 0, resp_nva,
                                    nghttp3_arraylen(resp_nva), &dr);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_submit_response(conn, 4, resp_nva,
                                    nghttp3_arraylen(resp_nva), &dr);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(4, ==, stream_id);
  assert_false(fin);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);
  assert_int64(-1, ==, stream_id);
  assert_false(fin);

  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_wt_client(void) {
  static const nghttp3_callbacks fin_callbacks = {
    .wt_data_stream_open = wt_data_stream_open,
    .end_stream = wt_data_stream_end,
    .stop_sending = stop_sending,
    .reset_stream = reset_stream,
    .recv_wt_close_session = recv_wt_close_session,
    .stream_close2 = stream_close2,
  };
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/wt"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":protocol", "webtransport-h3"),
  };
  const nghttp3_nv respnva[] = {
    MAKE_NV(":status", "200"),
  };
  static const nghttp3_nv respnva_103[] = {
    MAKE_NV(":status", "103"),
  };
  int rv;
  int64_t stream_id;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int fin;
  nghttp3_settings_entry ents[] = {
    {
      .id = NGHTTP3_SETTINGS_ID_WT_ENABLED,
      .value = 1,
    },
    {
      .id = NGHTTP3_SETTINGS_ID_ENABLE_CONNECT_PROTOCOL,
      .value = 1,
    },
    {
      .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
      .value = 1,
    },
  };
  static const nghttp3_callbacks callbacks = {
    .wt_data_stream_open = wt_data_stream_open,
  };
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_settings settings;
  conn_options opts;
  nghttp3_ssize nconsumed;
  nghttp3_qpack_encoder qenc;
  userdata ud;
  size_t len;
  uint64_t varint;
  const uint8_t *p;
  nghttp3_stream *stream;
  uint32_t error_code;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_settings_default(&settings);
  settings.wt_enabled = 1;
  settings.h3_datagram = 1;

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* Open WebTransport bidi stream and write data */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 4,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(4, ==, stream_id);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_EXFR_WT_STREAM_BIDI, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(0, ==, varint);
  assert_ptr_equal(vec[0].base + vec[0].len, p);
  assert_uint64(1000, ==, vec[1].len);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 4, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 4, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read from bidi stream */
  nconsumed = nghttp3_conn_read_stream2(conn, 4, nulldata, sizeof(nulldata),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, ==, nconsumed);

  /* Open WebTransport uni stream and write data */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 14,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(14, ==, stream_id);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_EXFR_WT_STREAM_UNI, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(0, ==, varint);
  assert_ptr_equal(vec[0].base + vec[0].len, p);
  assert_uint64(1000, ==, vec[1].len);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 14, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 14, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read server uni stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 190);

  ud.wt_data_stream_open.ncalled = 0;
  ud.wt_data_stream_open.session_id = -1;
  ud.wt_data_stream_open.stream_id = -1;

  nconsumed =
    nghttp3_conn_read_stream2(conn, 15, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(1, ==, ud.wt_data_stream_open.ncalled);
  assert_int64(0, ==, ud.wt_data_stream_open.session_id);
  assert_int64(15, ==, ud.wt_data_stream_open.stream_id);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  /* Read server initiated bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  ud.wt_data_stream_open.ncalled = 0;
  ud.wt_data_stream_open.session_id = -1;
  ud.wt_data_stream_open.stream_id = -1;

  nconsumed = nghttp3_conn_read_stream2(conn, 1, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_EXFR_WT_STREAM_BIDI) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(1, ==, ud.wt_data_stream_open.ncalled);
  assert_int64(0, ==, ud.wt_data_stream_open.session_id);
  assert_int64(1, ==, ud.wt_data_stream_open.stream_id);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_not_null(stream->wt.session);
  assert_int64(0, ==, stream->wt.session->session_id);
  assert_int(NGHTTP3_REQ_STREAM_STATE_WT_DATA, ==, stream->rstate.state);

  /* Write server initiated bidirectional stream */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(1, ==, stream_id);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);

  assert_size(1000, ==, len);

  rv = nghttp3_conn_add_write_offset(conn, 1, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 1, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read capsule */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_DATA);
  buf.last = nghttp3_put_uvarint(
    buf.last, nghttp3_put_uvarintlen(NGHTTP3_EXFR_CPSL_WT_MAX_STREAMS_BIDI) +
                nghttp3_put_uvarintlen(nghttp3_put_uvarintlen(100)) +
                nghttp3_put_uvarintlen(100));
  buf.last =
    nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_CPSL_WT_MAX_STREAMS_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(100));
  buf.last = nghttp3_put_uvarint(buf.last, 100);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);
  assert_int(NGHTTP3_WT_CTRL_STREAM_STATE_TYPE, ==,
             stream->wt.session->rstate.state);

  /* Write WT_CLOSE_SESSION */
  rv = nghttp3_conn_close_wt_session(conn, 0, 0, NULL, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_FRAME_DATA, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(nghttp3_put_uvarintlen(NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION) +
                  nghttp3_put_uvarintlen(sizeof(uint32_t)) + sizeof(uint32_t),
                ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(sizeof(uint32_t), ==, varint);

  p = nghttp3_get_uint32be(&error_code, p);

  assert_uint32(0, ==, error_code);
  assert_ptr_equal(vec[0].base + vec[0].len, p);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Client waits for WebTransport session confirmation to unblock
     server initiated WebTransport streams. */
  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  /* Read and buffer server initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 190);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed =
    nghttp3_conn_read_stream2(conn, 15, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  /* Read and buffer server initiated bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed = nghttp3_conn_read_stream2(conn, 1, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_EXFR_WT_STREAM_BIDI) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_REQ_STREAM_STATE_WT_DATA, ==, stream->rstate.state);

  /* Unblock the streams upon WebTransport session establishment */
  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(2, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Client receives WebTransport data stream which specifies the
     regular existing stream as Session ID */
  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* Open a regular stream */
  rv = nghttp3_conn_submit_request(conn, 4, req_nva, nghttp3_arraylen(req_nva),
                                   NULL, NULL);

  assert_int(0, ==, rv);

  /* Read server initiated bidirectional stream which sets Session ID
     to 4, which is a regular stream. */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 4);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  nconsumed = nghttp3_conn_read_stream2(conn, 1, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Client receives 103 non-final response. */
  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva_103,
    .nvlen = nghttp3_arraylen(respnva_103),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_not_null(stream->wt.session);
  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);
  assert_false(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CONFIRMED);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_not_null(stream->wt.session);
  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);
  assert_true(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CONFIRMED);

  nghttp3_conn_del(conn);

  /* Receive empty data streams with FIN before confirmation. */
  opts.callbacks = &fin_callbacks;
  ud = (userdata){0};

  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 1, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);

  nconsumed = nghttp3_conn_read_stream2(conn, 5, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed = nghttp3_conn_read_stream2(conn, 5, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 15, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 19, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed = nghttp3_conn_read_stream2(conn, 19, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);
  assert_size(0, ==, ud.end_stream_cb.ncalled);
  assert_size(0, ==, ud.reset_stream_cb.ncalled);
  assert_size(0, ==, ud.stop_sending_cb.ncalled);

  /* Receive the CONNECT response, close capsule, and FIN in one read. */
  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      {
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 42,
        .error_msg =
          {
            .base = (uint8_t *)"done",
            .len = nghttp3_strlen_lit("done"),
          },
      },
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(4, ==, ud.wt_data_stream_open.ncalled);
  assert_size(4, ==, ud.end_stream_cb.ncalled);
  assert_size(1, ==, ud.recv_wt_close_session.ncalled);
  assert_int64(0, ==, ud.recv_wt_close_session.session_id);
  assert_uint32(42, ==, ud.recv_wt_close_session.wt_error_code);
  assert_memn_equal("done", nghttp3_strlen_lit("done"),
                    ud.recv_wt_close_session.error_msg,
                    ud.recv_wt_close_session.error_msglen);

  /* A unidirectional data stream must include its session ID. */
  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 23, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 1, 0);

  assert_ptrdiff(NGHTTP3_ERR_H3_GENERAL_PROTOCOL_ERROR, ==, nconsumed);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Client waits for WebTransport session confirmation to unblock
     server initiated WebTransport stream which is closed by
     server.  */
  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  /* Read and buffer server initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 190);

  ud = (userdata){0};

  nconsumed =
    nghttp3_conn_read_stream2(conn, 15, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 1, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  rv = nghttp3_conn_close_stream2(conn, 0x00, stream->node.id, 0x00, 0x00);

  assert_int(0, ==, rv);
  assert_size(0, ==, ud.stream_close2.ncalled);

  /* Unblock the streams upon WebTransport session establishment */
  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)respnva,
    .nvlen = nghttp3_arraylen(respnva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(1, ==, ud.wt_data_stream_open.ncalled);
  assert_size(1, ==, ud.stream_close2.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_null(stream);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Client waits for WebTransport session confirmation to unblock
     server initiated WebTransport stream, but the session stream is
     closed before confirmation. */
  setup_default_client_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = 3,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 3, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv =
    nghttp3_conn_submit_wt_request(conn, 0, nva, nghttp3_arraylen(nva), NULL);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  /* Read and buffer server initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 190);

  ud = (userdata){0};

  nconsumed =
    nghttp3_conn_read_stream2(conn, 15, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 1, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  rv = nghttp3_conn_close_stream2(conn, 0x00, 0, 0x00, 0x00);

  assert_int(0, ==, rv);
  assert_size(1, ==, ud.stream_close2.ncalled);

  stream = nghttp3_conn_find_stream(conn, 15);

  assert_not_null(stream);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);

  rv = nghttp3_conn_close_stream2(conn, 0x00, 15, 0x00, 0x00);

  assert_int(0, ==, rv);
  assert_size(2, ==, ud.stream_close2.ncalled);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_wt_server(void) {
  const uint8_t error_msg[] = "\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\x8A\xE3\x81\x93"
                              "\xE3\x81\x97\xE3\x82\x84\xE3\x81\x99";
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/wt"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":protocol", "webtransport-h3"),
  };
  const nghttp3_nv respnva[] = {
    MAKE_NV(":status", "200"),
  };
  const nghttp3_nv not_found_respnva[] = {
    MAKE_NV(":status", "404"),
  };
  int rv;
  int64_t stream_id;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int fin;
  nghttp3_settings_entry ents[] = {
    {
      .id = NGHTTP3_SETTINGS_ID_WT_ENABLED,
      .value = 1,
    },
    {
      .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
      .value = 1,
    },
  };
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf, *stream_buf;
  nghttp3_callbacks callbacks;
  nghttp3_settings settings;
  conn_options opts;
  nghttp3_ssize nconsumed;
  nghttp3_qpack_encoder qenc;
  userdata ud;
  size_t len;
  uint64_t varint;
  const uint8_t *p;
  nghttp3_stream *stream;
  uint32_t error_code;
  nghttp3_wt_session *wt_session;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  callbacks = (nghttp3_callbacks){
    .wt_data_stream_open = wt_data_stream_open,
  };

  nghttp3_settings_default(&settings);
  settings.wt_enabled = 1;
  settings.enable_connect_protocol = 1;
  settings.h3_datagram = 1;

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  /* Open WebTransport bidi stream and write data */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(1, ==, stream_id);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_EXFR_WT_STREAM_BIDI, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(0, ==, varint);
  assert_ptr_equal(vec[0].base + vec[0].len, p);
  assert_uint64(1000, ==, vec[1].len);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 1, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 1, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read from bidi stream */
  nconsumed = nghttp3_conn_read_stream2(conn, 1, nulldata, 907,
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, ==, nconsumed);

  /* Open WebTransport uni stream and write data */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 15,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(15, ==, stream_id);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_EXFR_WT_STREAM_UNI, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(0, ==, varint);
  assert_ptr_equal(vec[0].base + vec[0].len, p);
  assert_uint64(1000, ==, vec[1].len);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 15, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 15, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read client uni stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 190);

  ud.wt_data_stream_open.ncalled = 0;
  ud.wt_data_stream_open.session_id = -1;
  ud.wt_data_stream_open.stream_id = -1;

  nconsumed =
    nghttp3_conn_read_stream2(conn, 14, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(1, ==, ud.wt_data_stream_open.ncalled);
  assert_int64(0, ==, ud.wt_data_stream_open.session_id);
  assert_int64(14, ==, ud.wt_data_stream_open.stream_id);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  /* Read client initiated bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  ud.wt_data_stream_open.ncalled = 0;
  ud.wt_data_stream_open.session_id = -1;
  ud.wt_data_stream_open.stream_id = -1;

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_EXFR_WT_STREAM_BIDI) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(1, ==, ud.wt_data_stream_open.ncalled);
  assert_int64(0, ==, ud.wt_data_stream_open.session_id);
  assert_int64(4, ==, ud.wt_data_stream_open.stream_id);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_not_null(stream->wt.session);
  assert_int64(0, ==, stream->wt.session->session_id);
  assert_int(NGHTTP3_REQ_STREAM_STATE_WT_DATA, ==, stream->rstate.state);

  /* Write server initiated bidirectional stream */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 4,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(4, ==, stream_id);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);

  assert_size(1000, ==, len);

  rv = nghttp3_conn_add_write_offset(conn, 4, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 4, len);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, ==, sveccnt);

  /* Read capsule */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_FRAME_DATA);
  buf.last = nghttp3_put_uvarint(
    buf.last, nghttp3_put_uvarintlen(NGHTTP3_EXFR_CPSL_WT_MAX_STREAMS_BIDI) +
                nghttp3_put_uvarintlen(nghttp3_put_uvarintlen(100)) +
                nghttp3_put_uvarintlen(100));
  buf.last =
    nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_CPSL_WT_MAX_STREAMS_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, nghttp3_put_uvarintlen(100));
  buf.last = nghttp3_put_uvarint(buf.last, 100);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);
  assert_int(NGHTTP3_WT_CTRL_STREAM_STATE_TYPE, ==,
             stream->wt.session->rstate.state);

  /* Write WT_CLOSE_SESSION */
  rv = nghttp3_conn_close_wt_session(conn, 0, 0, error_msg,
                                     nghttp3_strlen_lit(error_msg));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_true(fin);

  p = nghttp3_get_uvarint(&varint, vec[0].base);

  assert_uint64(NGHTTP3_FRAME_DATA, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(
    nghttp3_put_uvarintlen(NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION) +
      nghttp3_put_uvarintlen(sizeof(uint32_t) + nghttp3_strlen_lit(error_msg)) +
      sizeof(uint32_t) + nghttp3_strlen_lit(error_msg),
    ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION, ==, varint);

  p = nghttp3_get_uvarint(&varint, p);

  assert_uint64(sizeof(uint32_t) + nghttp3_strlen_lit(error_msg), ==, varint);

  p = nghttp3_get_uint32be(&error_code, p);

  assert_uint32(0, ==, error_code);
  assert_ptr_equal(vec[0].base + vec[0].len, p);
  assert_memn_equal(error_msg, nghttp3_strlen_lit(error_msg), vec[1].base,
                    vec[1].len);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Submitting WT response before receiving SETTINGS is error */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(NGHTTP3_ERR_INVALID_STATE, ==, rv);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Get fin on wt control stream */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_true(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CLOSED);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Get fin on wt control stream before confirmation */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(NGHTTP3_ERR_INVALID_STATE, ==, rv);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Get fin on wt control stream before confirmation with wt data
     stream */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);
  assert_not_null(stream->wt.session);
  assert_true(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CLOSED);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(NGHTTP3_ERR_INVALID_STATE, ==, rv);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);

  nconsumed = nghttp3_conn_read_stream2(conn, 8, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, NULL, 0, /* fin = */ 1, 0);

  assert_ptrdiff(0, ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 8);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Get HEADERS with fin on wt control stream */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 1, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(NGHTTP3_ERR_INVALID_STATE, ==, rv);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Server receives WebTransport stream before getting WebTransport
     session stream. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* Read and buffer client initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 111);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed =
    nghttp3_conn_read_stream2(conn, 14, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  /* Read and buffer client initiated bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_EXFR_WT_STREAM_BIDI) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_REQ_STREAM_STATE_WT_DATA, ==, stream->rstate.state);

  /* Read WebTransport session stream and confirm it, then unblock the
     streams. */
  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  ud.wt_data_stream_open.ncalled = 0;

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);
  assert_size(0, ==, ud.wt_data_stream_open.ncalled);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);
  assert_size(2, ==, ud.wt_data_stream_open.ncalled);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_false(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* WebTransport session stream is created by PRIORITY_UPDATE
     frame. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  fr.priority_update = (nghttp3_frame_priority_update){
    .type = NGHTTP3_FRAME_PRIORITY_UPDATE,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);
  rv = nghttp3_conn_add_write_offset(conn, 0, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, 0, len);

  assert_int(0, ==, rv);
  assert_not_null(stream->wt.session);
  assert_int64(0, ==, stream->wt.session->session_id);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Server receives WebTransport stream before getting client SETTINGS. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* Read and buffer client initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 111);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 14, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Server receives WebTransport stream before getting client
     SETTINGS which lacks mandatory entries. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_conn_set_max_client_streams_bidi(conn, 10);

  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  /* Read and buffer client initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 111);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 14, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_STREAM_TYPE_WT_STREAM) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream);
  assert_true(stream->flags & NGHTTP3_STREAM_FLAG_WT_SESSION_BLOCKED);
  assert_int(NGHTTP3_WT_STREAM_STATE_DATA, ==, stream->rstate.state);

  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    /* Remove a mandatory setting. */
    .niv = nghttp3_arraylen(ents) - 1,
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Closed WebTransport data streams are removed from stream chain. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(0, ==, stream_id);
  assert_false(fin);

  conn_finish_write(conn, vec, (size_t)sveccnt);

  /* Read client initiated unidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_WT_STREAM);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 111);

  nconsumed =
    nghttp3_conn_read_stream2(conn, 14, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff(0, <, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_not_null(stream->wt.session);

  /* Read client bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 67);

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(0, <, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream->wt.session);

  /* Open server unidirectional stream */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 0, 15,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_close_stream(conn, 4, 0);

  assert_int(0, ==, rv);
  assert_null(nghttp3_conn_find_stream(conn, 4));

  stream = nghttp3_conn_find_stream(conn, 15);

  wt_session = stream->wt.session;

  assert_ptr_equal(stream, wt_session->head);
  assert_null(stream->wt.prev);
  assert_ptr_equal(nghttp3_conn_find_stream(conn, 14), stream->wt.next);

  stream = nghttp3_conn_find_stream(conn, 14);

  assert_null(stream->wt.next);
  assert_ptr_equal(wt_session->head, stream->wt.prev);

  rv = nghttp3_conn_close_stream(conn, 15, 0);

  assert_int(0, ==, rv);
  assert_null(nghttp3_conn_find_stream(conn, 15));
  assert_ptr_equal(stream, wt_session->head);
  assert_null(stream->wt.prev);
  assert_null(stream->wt.next);

  rv = nghttp3_conn_close_stream(conn, 14, 0);

  assert_int(0, ==, rv);
  assert_null(nghttp3_conn_find_stream(conn, 14));
  assert_null(wt_session->head);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Buffer the request body of CONNECT request until WebTransport
     session is accepted. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  len = nghttp3_buf_len(&buf);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 999,
      },
  };

  nghttp3_write_frame(&buf, &fr);
  len = nghttp3_buf_len(&buf) - len;

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&buf) - len), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_size(1, ==, nghttp3_ringbuf_len(&stream->inq));

  stream_buf = nghttp3_ringbuf_get(&stream->inq, 0);

  assert_size(len, ==, nghttp3_buf_len(stream_buf));
  assert_memory_equal(len, buf.last - len, stream_buf->pos);

  rv = nghttp3_conn_submit_wt_response(conn, 0, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, 0, 0);

  assert_int(0, ==, rv);
  /* This is because the capsule is WT_CLOSE_SESSION. */
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Buffer the request body of CONNECT request, and then reject
     WebTransport session. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);
  len = nghttp3_buf_len(&buf);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 999,
      },
  };

  nghttp3_write_frame(&buf, &fr);
  len = nghttp3_buf_len(&buf) - len;

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)(nghttp3_buf_len(&buf) - len), ==, nconsumed);

  rv = nghttp3_conn_submit_response(conn, 0, not_found_respnva,
                                    nghttp3_arraylen(not_found_respnva), NULL);

  assert_int(0, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 0);

  /* Verify that buffer still exists */
  assert_size(1, ==, nghttp3_ringbuf_len(&stream->inq));

  stream_buf = nghttp3_ringbuf_get(&stream->inq, 0);

  assert_size(len, ==, nghttp3_buf_len(stream_buf));
  assert_memory_equal(len, buf.last - len, stream_buf->pos);
  /* The application should tell QUIC stack to send STOP_SENDING in
     this case. */
  assert_int(NGHTTP3_REQ_STREAM_STATE_FRAME_TYPE, ==, stream->rstate.state);

  nghttp3_conn_del(conn);

  /* Server refuses WebTransport upgrade request in end_headers
     callback. */
  callbacks = (nghttp3_callbacks){
    .end_headers = end_headers_404,
  };

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
  };

  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);

  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, &qenc, 0, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 0, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 0);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  /* Reject WebTransport data stream with session ID set to 0. */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 67);

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

static void conn_server_accept_wt(nghttp3_conn *conn, int64_t session_id,
                                  nghttp3_qpack_encoder *qenc) {
  const nghttp3_nv nva[] = {
    MAKE_NV(":path", "/wt"),
    MAKE_NV(":authority", "example.com"),
    MAKE_NV(":scheme", "https"),
    MAKE_NV(":method", "CONNECT"),
    MAKE_NV(":protocol", "webtransport-h3"),
  };
  const nghttp3_nv respnva[] = {
    MAKE_NV(":status", "200"),
  };
  int rv;
  nghttp3_settings_entry ents[] = {
    {
      .id = NGHTTP3_SETTINGS_ID_WT_ENABLED,
      .value = 1,
    },
    {
      .id = NGHTTP3_SETTINGS_ID_H3_DATAGRAM,
      .value = 1,
    },
  };
  nghttp3_frame fr;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  int fin;
  size_t len;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_STREAM_TYPE_CONTROL);

  fr.settings = (nghttp3_frame_settings){
    .type = NGHTTP3_FRAME_SETTINGS,
    .niv = nghttp3_arraylen(ents),
    .iv = ents,
  };

  nghttp3_write_frame(&buf, &fr);

  nconsumed = nghttp3_conn_read_stream2(conn, 2, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  fr.headers = (nghttp3_frame_headers){
    .type = NGHTTP3_FRAME_HEADERS,
    .nva = (nghttp3_nv *)nva,
    .nvlen = nghttp3_arraylen(nva),
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame_qpack(&buf, qenc, session_id, &fr);

  nconsumed =
    nghttp3_conn_read_stream2(conn, session_id, buf.pos, nghttp3_buf_len(&buf),
                              /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  rv = nghttp3_conn_submit_wt_response(conn, session_id, respnva,
                                       nghttp3_arraylen(respnva));

  assert_int(0, ==, rv);

  rv = nghttp3_conn_server_confirm_wt_session(conn, session_id, 0);

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(0, <, sveccnt);
  assert_int64(session_id, ==, stream_id);

  len = (size_t)nghttp3_vec_len(vec, (size_t)sveccnt);

  rv = nghttp3_conn_add_write_offset(conn, stream_id, len);

  assert_int(0, ==, rv);

  rv = nghttp3_conn_add_ack_offset(conn, stream_id, len);

  assert_int(0, ==, rv);
}

void test_nghttp3_conn_wt_read_capsule(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_settings settings;
  static const nghttp3_callbacks callbacks = {
    .recv_wt_close_session = recv_wt_close_session,
  };
  nghttp3_qpack_encoder qenc;
  conn_options opts;
  nghttp3_frame fr;
  uint8_t rawbuf[2048];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_stream *stream;
  int rv;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  userdata ud;
  int fin;
  nghttp3_wt_session *wts;
  size_t i;
  uint8_t too_long_msg[1025];
  uint64_t cpsl_payloadlen;

  memset(too_long_msg, 'Z', sizeof(too_long_msg));

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_settings_default(&settings);
  settings.wt_enabled = 1;
  settings.enable_connect_protocol = 1;
  settings.h3_datagram = 1;

  opts = (conn_options){
    .callbacks = &callbacks,
    .settings = &settings,
    .user_data = &ud,
  };

  /* Read WT_CLOSE_SESSION */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 999,
        .error_msg =
          {
            .base = (uint8_t *)"bye",
            .len = nghttp3_strlen_lit("bye"),
          },
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame(&buf, &fr);

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(1, ==, ud.recv_wt_close_session.ncalled);
  assert_int64(4, ==, ud.recv_wt_close_session.session_id);
  assert_uint32(999, ==, ud.recv_wt_close_session.wt_error_code);
  assert_memn_equal("bye", nghttp3_strlen_lit("bye"),
                    ud.recv_wt_close_session.error_msg,
                    ud.recv_wt_close_session.error_msglen);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  wts = stream->wt.session;

  assert_uint32(999, ==, wts->rx.error_code);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  ud.data.left = 1000;
  ud.data.step = 1000;

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(1, ==, stream_id);

  /* Data is produced but we already call reset_stream callback, so
     QUIC stack should discard or reject it. */

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Read WT_CLOSE_SESSION without error message */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 1000000007,
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame(&buf, &fr);

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(1, ==, ud.recv_wt_close_session.ncalled);
  assert_int64(4, ==, ud.recv_wt_close_session.session_id);
  assert_uint32(1000000007, ==, ud.recv_wt_close_session.wt_error_code);
  assert_size(0, ==, ud.recv_wt_close_session.error_msglen);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  stream = nghttp3_conn_find_stream(conn, 1);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  /* New wt data stream is rejected */
  nghttp3_buf_reset(&buf);
  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 4);

  nconsumed = nghttp3_conn_read_stream2(conn, 8, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 8);

  assert_not_null(stream);
  assert_int(NGHTTP3_REQ_STREAM_STATE_IGN_REST, ==, stream->rstate.state);

  /* Creating new wt data stream is rejected */
  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 5,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(NGHTTP3_ERR_INVALID_STATE, ==, rv);

  stream = nghttp3_conn_find_stream(conn, 5);

  assert_null(stream);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Read WT_CLOSE_SESSION one byte a time */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = 999,
        .error_msg =
          {
            .base = (uint8_t *)"bye",
            .len = nghttp3_strlen_lit("bye"),
          },
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame(&buf, &fr);

  ud = (userdata){0};

  for (i = 0; i < nghttp3_buf_len(&buf) - 1; ++i) {
    nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos + i, 1,
                                          /* fin = */ 0, 0);

    assert_ptrdiff(1, ==, nconsumed);
  }

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos + i, 1,
                                        /* fin = */ 0, 0);

  assert_ptrdiff(1, ==, nconsumed);
  assert_size(1, ==, ud.recv_wt_close_session.ncalled);
  assert_int64(4, ==, ud.recv_wt_close_session.session_id);
  assert_uint32(999, ==, ud.recv_wt_close_session.wt_error_code);
  assert_memn_equal("bye", nghttp3_strlen_lit("bye"),
                    ud.recv_wt_close_session.error_msg,
                    ud.recv_wt_close_session.error_msglen);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Read WT_CLOSE_SESSION with error message exceeding 1024 bytes. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = UINT32_MAX,
        .error_msg =
          {
            .base = too_long_msg,
            .len = sizeof(too_long_msg),
          },
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame(&buf, &fr);

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(0, ==, ud.recv_wt_close_session.ncalled);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_true(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CLOSED);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Read WT_CLOSE_SESSION with the largest error message. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = UINT32_MAX,
        .error_msg =
          {
            .base = too_long_msg,
            .len = sizeof(too_long_msg) - 1,
          },
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_write_frame(&buf, &fr);

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(1, ==, ud.recv_wt_close_session.ncalled);
  assert_int64(4, ==, ud.recv_wt_close_session.session_id);
  assert_uint32(UINT32_MAX, ==, ud.recv_wt_close_session.wt_error_code);
  assert_memn_equal(too_long_msg, sizeof(too_long_msg) - 1,
                    ud.recv_wt_close_session.error_msg,
                    ud.recv_wt_close_session.error_msglen);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);

  /* Read WT_CLOSE_SESSION with too short capsule length. */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 4, &qenc);

  rv =
    nghttp3_conn_open_wt_data_stream(conn, 4, 1,
                                     (&(nghttp3_data_reader){
                                       .read_data = step_then_block_read_data,
                                     }),
                                     NULL);

  assert_int(0, ==, rv);

  fr.cpsl = (nghttp3_frame_ex_cpsl){
    .type = NGHTTP3_FRAME_EX_CPSL,
    .fr.wt_close_session =
      (nghttp3_exfr_cpsl_wt_close_session){
        .type = NGHTTP3_EXFR_CPSL_WT_CLOSE_SESSION,
        .error_code = UINT32_MAX,
      },
  };

  nghttp3_buf_reset(&buf);
  nghttp3_frame_write_cpsl_wt_close_session_len(&cpsl_payloadlen,
                                                &fr.cpsl.fr.wt_close_session);
  buf.last =
    nghttp3_frame_write_hd(buf.last, NGHTTP3_FRAME_DATA, cpsl_payloadlen - 1);
  buf.last =
    nghttp3_frame_write_hd(buf.last, fr.cpsl.fr.wt_close_session.type,
                           sizeof(fr.cpsl.fr.wt_close_session.error_code) - 1);
  buf.last =
    nghttp3_put_uint32be(buf.last, fr.cpsl.fr.wt_close_session.error_code);
  --buf.last;

  ud = (userdata){0};

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff((nghttp3_ssize)nghttp3_buf_len(&buf), ==, nconsumed);
  assert_size(0, ==, ud.recv_wt_close_session.ncalled);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_true(stream->wt.session->flags & NGHTTP3_WT_SESSION_FLAG_CLOSED);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}

void test_nghttp3_conn_wt_pri(void) {
  const nghttp3_mem *mem = nghttp3_mem_default();
  nghttp3_conn *conn;
  nghttp3_settings settings;
  nghttp3_qpack_encoder qenc;
  conn_options opts;
  uint8_t rawbuf[1024];
  nghttp3_buf buf;
  nghttp3_ssize nconsumed;
  nghttp3_stream *stream;
  int rv;
  nghttp3_vec vec[256];
  nghttp3_ssize sveccnt;
  int64_t stream_id;
  int fin;

  nghttp3_buf_wrap_init(&buf, rawbuf, sizeof(rawbuf));

  nghttp3_settings_default(&settings);
  settings.wt_enabled = 1;
  settings.enable_connect_protocol = 1;
  settings.h3_datagram = 1;

  opts = (conn_options){
    .settings = &settings,
  };

  /* Read WT_CLOSE_SESSION */
  setup_default_server_with_options(&conn, opts);
  nghttp3_qpack_encoder_init(&qenc, 0, NGHTTP3_TEST_MAP_SEED, mem);

  conn_write_initial_streams(conn);
  conn_server_accept_wt(conn, 0, &qenc);

  /* Read client initiated bidirectional stream */
  nghttp3_buf_reset(&buf);

  buf.last = nghttp3_put_uvarint(buf.last, NGHTTP3_EXFR_WT_STREAM_BIDI);
  buf.last = nghttp3_put_uvarint(buf.last, 0);
  buf.last = nghttp3_cpymem(buf.last, nulldata, 17);

  nconsumed = nghttp3_conn_read_stream2(conn, 4, buf.pos, nghttp3_buf_len(&buf),
                                        /* fin = */ 0, 0);

  assert_ptrdiff(
    (nghttp3_ssize)(nghttp3_put_uvarintlen(NGHTTP3_EXFR_WT_STREAM_BIDI) +
                    nghttp3_put_uvarintlen(0)),
    ==, nconsumed);

  stream = nghttp3_conn_find_stream(conn, 4);

  assert_not_null(stream);
  assert_not_null(stream->wt.session);

  rv = nghttp3_conn_open_wt_data_stream(conn, 0, 4,
                                        &(nghttp3_data_reader){
                                          .read_data = stream_step_read_data,
                                        },
                                        &(step_reader){
                                          .left = 16 * 1024,
                                          .step = 4096,
                                        });

  assert_int(0, ==, rv);

  /* Open server initiated bidirectional stream */
  rv = nghttp3_conn_open_wt_data_stream(conn, 0, 1,
                                        &(nghttp3_data_reader){
                                          .read_data = stream_step_read_data,
                                        },
                                        &(step_reader){
                                          .left = 16 * 1024,
                                          .step = 4096,
                                        });

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(2, ==, sveccnt);
  assert_int64(1, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  sveccnt = nghttp3_conn_writev_stream(conn, &stream_id, &fin, vec,
                                       nghttp3_arraylen(vec));

  assert_ptrdiff(1, ==, sveccnt);
  assert_int64(4, ==, stream_id);

  rv = nghttp3_conn_add_write_offset(
    conn, stream_id, (size_t)nghttp3_vec_len(vec, (size_t)sveccnt));

  assert_int(0, ==, rv);

  nghttp3_qpack_encoder_free(&qenc);
  nghttp3_conn_del(conn);
}
