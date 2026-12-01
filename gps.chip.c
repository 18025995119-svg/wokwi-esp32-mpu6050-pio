/*
 * NEO-6M GPS 模拟芯片 (Wokwi custom chip)
 * ---------------------------------------------------------------------------
 * 每 1 秒从 TX 引脚吐出一组 NMEA 0183 语句（GGA / RMC / GSA / GSV / VTG），
 * 波特率 9600、8N1，和真实 NEO-6M 的输出格式一致，可以直接喂给 TinyGPS++。
 * 位置从上海（31.230412N, 121.473701E）出发缓慢向东北漂移，模拟步行速度。
 *
 * 编译：wokwi-cli chip compile gps.chip.c -o gps.chip.wasm
 */

#include "wokwi-api.h"
#include "wokwi-api.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#define QUEUE_LEN 8
#define LINE_LEN  96

typedef struct {
  uart_dev_t uart;
  timer_t    timer;
  uint32_t   seconds;
  char       q[QUEUE_LEN][LINE_LEN];
  uint8_t    head;
  uint8_t    tail;
  double     lat;   /* 十进制度，北纬为正 */
  double     lon;   /* 十进制度，东经为正 */
} chip_state_t;

static void pump(chip_state_t *c);

/* 把 $<body>*CS 整帧压入发送队列，CS 为 body 的异或校验 */
static void queue_sentence(chip_state_t *c, const char *body) {
  uint8_t cs = 0;
  for (const char *p = body; *p; p++) {
    cs ^= (uint8_t)*p;
  }
  uint8_t slot = (c->tail + 1) % QUEUE_LEN;
  if (slot == c->head) {
    return;  /* 队列满，丢帧（正常不会发生） */
  }
  snprintf(c->q[c->tail], LINE_LEN, "$%s*%02X\r\n", body, cs);
  c->tail = slot;
}

/* 十进制度 -> ddmm.mmmm / dddmm.mmmm + 半球 */
static void to_nmea_coord(double deg, int width, char pos_hemi, char neg_hemi,
                          char *out, size_t out_len) {
  char hemi = deg >= 0.0 ? pos_hemi : neg_hemi;
  double a = fabs(deg);
  int    d = (int)a;
  double m = (a - d) * 60.0;
  snprintf(out, out_len, "%0*d%07.4f,%c", width, d, m, hemi);
}

static uint8_t on_write_done(void *user_data) {
  pump((chip_state_t *)user_data);
  return 0;
}

static void pump(chip_state_t *c) {
  while (c->head != c->tail) {
    const char *line = c->q[c->head];
    if (!uart_write(c->uart, (uint8_t *)line, (uint32_t)strlen(line))) {
      return;  /* 串口忙，等 write_done 再续 */
    }
    c->head = (c->head + 1) % QUEUE_LEN;
  }
}

static void on_timer(void *user_data) {
  chip_state_t *c = (chip_state_t *)user_data;

  c->seconds++;
  /* 约 1.2 m/s 的"步行"漂移 */
  c->lat += 0.0000100;
  c->lon += 0.0000080;

  char latbuf[24];
  char lonbuf[24];
  to_nmea_coord(c->lat, 2, 'N', 'S', latbuf, sizeof latbuf);
  to_nmea_coord(c->lon, 3, 'E', 'W', lonbuf, sizeof lonbuf);

  uint32_t t = c->seconds;
  int hh = (int)((t / 3600) % 24);
  int mm = (int)((t / 60) % 60);
  int ss = (int)(t % 60);

  char body[LINE_LEN];

  /* GGA: 定位质量 + 卫星数 + 海拔 */
  snprintf(body, sizeof body,
           "GPGGA,%02d%02d%02d.00,%s,%s,1,09,0.9,545.4,M,46.9,M,,",
           hh, mm, ss, latbuf, lonbuf);
  queue_sentence(c, body);

  /* RMC: 推荐最小定位信息 */
  snprintf(body, sizeof body,
           "GPRMC,%02d%02d%02d.00,A,%s,%s,0.8,45.0,010126,,,A",
           hh, mm, ss, latbuf, lonbuf);
  queue_sentence(c, body);

  /* GSA: 参与解算的卫星 */
  queue_sentence(c, "GPGSA,A,3,05,09,12,24,25,29,31,15,18,,,,2.5,1.3,2.1");

  /* GSV: 可见卫星的信噪比 */
  queue_sentence(c,
                 "GPGSV,2,1,09,05,42,081,45,09,31,162,43,12,17,308,41,15,07,344,39");
  queue_sentence(c,
                 "GPGSV,2,2,09,18,22,228,45,24,55,203,48,25,13,096,36,29,63,318,49");

  /* VTG: 地速 */
  queue_sentence(c, "GPVTG,45.0,T,,M,0.8,N,1.5,K,A");

  pump(c);
}

void chip_init(void) {
  chip_state_t *c = (chip_state_t *)malloc(sizeof(chip_state_t));
  memset(c, 0, sizeof(chip_state_t));
  c->lat = 31.230412;
  c->lon = 121.473701;

  const uart_config_t uart_cfg = {
    .tx = pin_init("TX", INPUT_PULLUP),
    .rx = NO_PIN,
    .baud_rate = 9600,
    .rx_data = NULL,
    .write_done = on_write_done,
    .user_data = c,
  };
  c->uart = uart_init(&uart_cfg);

  const timer_config_t timer_cfg = {
    .callback = on_timer,
    .user_data = c,
  };
  c->timer = timer_init(&timer_cfg);
  timer_start(c->timer, 1000000, true);  /* 1 Hz */
}
