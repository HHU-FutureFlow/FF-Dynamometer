/**
 * @file hist_logger.h
 * @brief Non-blocking W25Q80 circular history logger (0.1 s sample rate).
 */
#ifndef HIST_LOGGER_H
#define HIST_LOGGER_H

#include <stdbool.h>
#include <stdint.h>
#include "fw_layout.h"
#include "w25q80.h"

#define HIST_FIFO_CAP 32U

typedef enum {
  HIST_IDLE = 0,
  HIST_ERASING = 1,
} HistState_t;

typedef struct {
  const FlashDev_t *dev;
  HistState_t state;
  uint32_t next_seq;
  uint32_t oldest_seq;
  uint16_t cur_sector;
  uint16_t cur_slot;
  bool     cur_sector_ready;

  HistRecord_t page_buf[W25Q_LOG_RECORDS_PER_PAGE];
  uint8_t  page_count;
  uint8_t  page_target_max;

  HistRecord_t fifo[HIST_FIFO_CAP];
  uint8_t  fifo_head;
  uint8_t  fifo_tail;
  uint8_t  fifo_count;
} HistLogger_t;

void hist_init(HistLogger_t *log, const FlashDev_t *dev);
void hist_push_sample(HistLogger_t *log, uint32_t uptime_100ms, int32_t current_ma,
                      uint16_t voltage_mv, int16_t temp_01c);
void hist_poll(HistLogger_t *log);
int  hist_flush(HistLogger_t *log);
int  hist_clear(HistLogger_t *log);
void hist_get_info(const HistLogger_t *log, uint32_t *oldest_seq,
                   uint32_t *newest_seq, uint32_t *count);
int  hist_read_seq(HistLogger_t *log, uint32_t start_seq, HistRecord_t *out,
                   uint8_t max_count, uint8_t *actual_count);

#endif /* HIST_LOGGER_H */
