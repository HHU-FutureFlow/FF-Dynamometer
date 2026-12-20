#include "hist_logger.h"
#include <string.h>

static uint32_t sector_addr(uint16_t s) {
  return W25Q_LOG_START_ADDR + ((uint32_t)s * W25Q_SECTOR_SIZE);
}

static void update_page_max(HistLogger_t *log) {
  log->page_target_max = (uint8_t)(W25Q_LOG_RECORDS_PER_PAGE - (log->cur_slot % W25Q_LOG_RECORDS_PER_PAGE));
}

static void drain_fifo_to_page(HistLogger_t *log) {
  while (log->fifo_count > 0U && log->page_count < log->page_target_max) {
    log->page_buf[log->page_count++] = log->fifo[log->fifo_tail];
    log->fifo_tail = (uint8_t)((log->fifo_tail + 1U) % HIST_FIFO_CAP);
    log->fifo_count--;
  }
}

static void adjust_oldest_before_erase(HistLogger_t *log, uint16_t s) {
  uint32_t seq0 = 0xFFFFFFFFUL;
  if (log->dev->read(sector_addr(s), (uint8_t *)&seq0, sizeof(seq0)) == 0 &&
      seq0 != 0xFFFFFFFFUL) {
    uint32_t next_oldest = seq0 + W25Q_LOG_RECORDS_PER_SECTOR;
    if (next_oldest > log->oldest_seq) {
      log->oldest_seq = next_oldest;
    }
  }
}

static int commit_page_buf(HistLogger_t *log) {
  uint32_t addr = sector_addr(log->cur_sector) + ((uint32_t)log->cur_slot * sizeof(HistRecord_t));
  if (log->dev->page_prog(addr, (const uint8_t *)log->page_buf,
                          (size_t)log->page_count * sizeof(HistRecord_t)) != 0) {
    return -1;
  }
  log->cur_slot = (uint16_t)(log->cur_slot + log->page_count);
  log->page_count = 0U;
  if (log->cur_slot >= W25Q_LOG_RECORDS_PER_SECTOR) {
    log->cur_slot = 0U;
    log->cur_sector = (uint16_t)((log->cur_sector + 1U) % W25Q_LOG_SECTOR_COUNT);
    log->cur_sector_ready = false;
  }
  update_page_max(log);
  return 0;
}

void hist_init(HistLogger_t *log, const FlashDev_t *dev) {
  memset(log, 0, sizeof(*log));
  log->dev = dev;
  log->state = HIST_IDLE;
  log->cur_sector_ready = true;
  update_page_max(log);

  if (!dev) return;

  bool found = false;
  uint16_t best_s = 0U;
  uint32_t best_seq0 = 0U;
  uint32_t min_seq0 = 0xFFFFFFFFUL;

  for (uint16_t s = 0U; s < W25Q_LOG_SECTOR_COUNT; s++) {
    uint32_t seq0 = 0xFFFFFFFFUL;
    if (dev->read(sector_addr(s), (uint8_t *)&seq0, sizeof(seq0)) == 0 &&
        seq0 != 0xFFFFFFFFUL) {
      if (!found || seq0 > best_seq0) {
        best_seq0 = seq0;
        best_s = s;
        found = true;
      }
      if (seq0 < min_seq0) {
        min_seq0 = seq0;
      }
    }
  }

  if (!found) {
    log->next_seq = 0U;
    log->oldest_seq = 0U;
    log->cur_sector = 0U;
    log->cur_slot = 0U;
    log->cur_sector_ready = true;
    return;
  }

  /* Binary search for first erased slot in best_s */
  uint16_t lo = 0U;
  uint16_t hi = W25Q_LOG_RECORDS_PER_SECTOR;
  while (lo < hi) {
    uint16_t mid = (uint16_t)(lo + (hi - lo) / 2U);
    uint32_t sseq = 0xFFFFFFFFUL;
    (void)dev->read(sector_addr(best_s) + ((uint32_t)mid * sizeof(HistRecord_t)),
                    (uint8_t *)&sseq, sizeof(sseq));
    if (sseq != 0xFFFFFFFFUL) {
      lo = (uint16_t)(mid + 1U);
    } else {
      hi = mid;
    }
  }

  log->oldest_seq = min_seq0;
  if (lo < W25Q_LOG_RECORDS_PER_SECTOR) {
    log->cur_sector = best_s;
    log->cur_slot = lo;
    log->next_seq = best_seq0 + lo;
    log->cur_sector_ready = true;
  } else {
    log->cur_sector = (uint16_t)((best_s + 1U) % W25Q_LOG_SECTOR_COUNT);
    log->cur_slot = 0U;
    log->next_seq = best_seq0 + W25Q_LOG_RECORDS_PER_SECTOR;
    uint32_t nxt_seq0 = 0xFFFFFFFFUL;
    (void)dev->read(sector_addr(log->cur_sector), (uint8_t *)&nxt_seq0, sizeof(nxt_seq0));
    log->cur_sector_ready = (nxt_seq0 == 0xFFFFFFFFUL);
  }
  update_page_max(log);
}

void hist_push_sample(HistLogger_t *log, uint32_t uptime_100ms, int32_t current_ma,
                      uint16_t voltage_mv, int16_t temp_01c) {
  if (!log) return;
  HistRecord_t rec = {
      .seq = log->next_seq++,
      .uptime_100ms = uptime_100ms,
      .current_ma = current_ma,
      .voltage_mv = voltage_mv,
      .temp_01c = temp_01c,
  };
  if (log->fifo_count == HIST_FIFO_CAP) {
    log->fifo_tail = (uint8_t)((log->fifo_tail + 1U) % HIST_FIFO_CAP);
    log->fifo_count--;
  }
  log->fifo[log->fifo_head] = rec;
  log->fifo_head = (uint8_t)((log->fifo_head + 1U) % HIST_FIFO_CAP);
  log->fifo_count++;
}

void hist_poll(HistLogger_t *log) {
  if (!log || !log->dev) return;

  if (log->state == HIST_ERASING) {
    if (log->dev->is_busy()) {
      return;
    }
    log->state = HIST_IDLE;
    log->cur_sector_ready = true;
  }

  drain_fifo_to_page(log);

  if (log->page_count >= log->page_target_max) {
    if (log->cur_slot == 0U && !log->cur_sector_ready) {
      adjust_oldest_before_erase(log, log->cur_sector);
      if (log->dev->sector_erase_start(sector_addr(log->cur_sector)) == 0) {
        log->state = HIST_ERASING;
      }
      return;
    }
    (void)commit_page_buf(log);
  }
}

int hist_flush(HistLogger_t *log) {
  if (!log || !log->dev) return -1;

  while (log->fifo_count > 0U || log->page_count > 0U) {
    if (log->state == HIST_ERASING) {
      while (log->dev->is_busy()) {}
      log->state = HIST_IDLE;
      log->cur_sector_ready = true;
    }
    drain_fifo_to_page(log);
    if (log->page_count > 0U) {
      if (log->cur_slot == 0U && !log->cur_sector_ready) {
        adjust_oldest_before_erase(log, log->cur_sector);
        if (log->dev->sector_erase_start(sector_addr(log->cur_sector)) != 0) return -1;
        while (log->dev->is_busy()) {}
        log->cur_sector_ready = true;
      }
      if (commit_page_buf(log) != 0) return -1;
    }
  }
  return 0;
}

int hist_clear(HistLogger_t *log) {
  if (!log || !log->dev) return -1;
  while (log->dev->is_busy()) {}
  for (uint16_t s = 0U; s < W25Q_LOG_SECTOR_COUNT; s++) {
    if (log->dev->sector_erase_start(sector_addr(s)) != 0) return -1;
    while (log->dev->is_busy()) {}
  }
  log->state = HIST_IDLE;
  log->next_seq = 0U;
  log->oldest_seq = 0U;
  log->cur_sector = 0U;
  log->cur_slot = 0U;
  log->cur_sector_ready = true;
  log->page_count = 0U;
  log->fifo_head = 0U;
  log->fifo_tail = 0U;
  log->fifo_count = 0U;
  update_page_max(log);
  return 0;
}

void hist_get_info(const HistLogger_t *log, uint32_t *oldest_seq,
                   uint32_t *newest_seq, uint32_t *count) {
  if (!log) return;
  uint32_t cnt = (log->next_seq >= log->oldest_seq) ? (log->next_seq - log->oldest_seq) : 0U;
  if (oldest_seq) *oldest_seq = log->oldest_seq;
  if (newest_seq) *newest_seq = (cnt > 0U) ? (log->next_seq - 1U) : 0U;
  if (count) *count = cnt;
}

int hist_read_seq(HistLogger_t *log, uint32_t start_seq, HistRecord_t *out,
                  uint8_t max_count, uint8_t *actual_count) {
  if (!log || !log->dev || !out || !actual_count) return -1;
  *actual_count = 0U;

  if (hist_flush(log) != 0) return -1;
  if (log->next_seq <= log->oldest_seq) return 0;

  if (start_seq < log->oldest_seq) start_seq = log->oldest_seq;
  if (start_seq >= log->next_seq) return 0;

  uint32_t avail = log->next_seq - start_seq;
  uint8_t n = (avail < max_count) ? (uint8_t)avail : max_count;
  uint32_t cur_base_seq = log->next_seq - log->cur_slot;

  for (uint8_t i = 0U; i < n; i++) {
    uint32_t tseq = start_seq + i;
    uint16_t s;
    uint16_t slot = (uint16_t)(tseq % W25Q_LOG_RECORDS_PER_SECTOR);
    if (tseq >= cur_base_seq) {
      s = log->cur_sector;
    } else {
      uint32_t sectors_back = ((cur_base_seq - 1U - tseq) / W25Q_LOG_RECORDS_PER_SECTOR) + 1U;
      s = (uint16_t)((log->cur_sector + W25Q_LOG_SECTOR_COUNT - (sectors_back % W25Q_LOG_SECTOR_COUNT)) %
                     W25Q_LOG_SECTOR_COUNT);
    }
    uint32_t addr = sector_addr(s) + ((uint32_t)slot * sizeof(HistRecord_t));
    if (log->dev->read(addr, (uint8_t *)&out[i], sizeof(HistRecord_t)) != 0) {
      return -1;
    }
    if (out[i].seq != tseq) {
      return -2;
    }
    (*actual_count)++;
  }
  return 0;
}
