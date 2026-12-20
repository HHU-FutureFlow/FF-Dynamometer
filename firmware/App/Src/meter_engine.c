#include "meter_engine.h"
#include <string.h>

static uint32_t abs_u32(int32_t v) {
  return (v < 0) ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
}

void meter_init(MeterEngine_t *m, const DeviceConfig_t *cfg) {
  memset(m, 0, sizeof(*m));
  m->cfg = cfg;
}

void meter_update_cfg(MeterEngine_t *m, const DeviceConfig_t *cfg) {
  if (m) m->cfg = cfg;
}

void meter_reset_energy(MeterEngine_t *m) {
  if (!m) return;
  m->uas_acc = 0ULL;
  m->uws_acc = 0ULL;
  m->mah = 0U;
  m->mwh = 0U;
}

void meter_reset_stats(MeterEngine_t *m) {
  if (!m) return;
  meter_reset_energy(m);
  m->has_stats = false;
  m->v_min_mv = 0U;
  m->v_max_mv = 0U;
  m->i_max_ma = 0U;
  m->p_max_mw = 0U;
  m->t_max_01c = m->last_temp_01c;
  m->p_sum_mw = 0ULL;
  m->stat_cnt = 0U;
  m->session_ms = 0U;
}

void meter_step_10ms(MeterEngine_t *m, int16_t shunt_raw, uint16_t bus_raw,
                     bool ina_ok, int16_t temp_01c, bool lm75_ok, uint32_t dt_ms) {
  if (!m || !m->cfg) return;

  if (!lm75_ok) {
    if (m->lm75_err_cnt < 255U) m->lm75_err_cnt++;
  } else {
    m->lm75_err_cnt = 0U;
    m->last_temp_01c = temp_01c;
    if (!m->has_temp || temp_01c > m->t_max_01c) {
      m->t_max_01c = temp_01c;
      m->has_temp = true;
    }
  }

  if (!ina_ok) {
    if (m->ina_err_cnt < 255U) m->ina_err_cnt++;
    return;
  }
  m->ina_err_cnt = 0U;

  /* Bus voltage: 1.25 mV/LSB */
  int64_t v_raw_mv = ((int64_t)bus_raw * 5LL) / 4LL;
  int64_t v_cal = (v_raw_mv * (int64_t)m->cfg->v_gain_ppm) / 1000000LL + (int64_t)m->cfg->v_offset_mv;
  if (v_cal < 0LL) v_cal = 0LL;
  if (v_cal > 65535LL) v_cal = 65535LL;
  uint16_t v_mv = (uint16_t)v_cal;

  /* Shunt voltage: 2.5 uV/LSB -> I_ma = (shunt_raw * 2500 / shunt_uohm) */
  uint32_t shunt_uohm = (m->cfg->shunt_uohm == 0U) ? 500U : m->cfg->shunt_uohm;
  int64_t i_cal = ((int64_t)shunt_raw * 2500LL * (int64_t)m->cfg->i_gain_ppm) /
                  ((int64_t)shunt_uohm * 1000000LL) +
                  (int64_t)m->cfg->i_offset_ma;
  int32_t i_ma = (int32_t)i_cal;

  m->last_v_mv = v_mv;
  m->last_i_ma = i_ma;
  m->v_sum_mv += v_mv;
  m->i_sum_ma += i_ma;
  m->win_cnt++;

  uint32_t abs_i = abs_u32(i_ma);
  uint64_t abs_p_mw = ((uint64_t)v_mv * (uint64_t)abs_i) / 1000ULL;

  if (dt_ms > 100U) dt_ms = 100U;
  m->session_ms += dt_ms;

  /* Session peak / min / avg statistics */
  if (!m->has_stats) {
    m->has_stats = true;
    m->v_min_mv = v_mv;
    m->v_max_mv = v_mv;
    m->i_max_ma = abs_i;
    m->p_max_mw = (uint32_t)abs_p_mw;
    if (m->has_temp) m->t_max_01c = m->last_temp_01c;
  } else {
    if (v_mv < m->v_min_mv) m->v_min_mv = v_mv;
    if (v_mv > m->v_max_mv) m->v_max_mv = v_mv;
    if (abs_i > m->i_max_ma) m->i_max_ma = abs_i;
    if ((uint32_t)abs_p_mw > m->p_max_mw) m->p_max_mw = (uint32_t)abs_p_mw;
  }
  m->p_sum_mw += abs_p_mw;
  m->stat_cnt++;

  if (abs_i >= 10U && dt_ms > 0U) {
    m->uas_acc += (uint64_t)abs_i * (uint64_t)dt_ms;
    m->uws_acc += abs_p_mw * (uint64_t)dt_ms;
    m->mah += (uint32_t)(m->uas_acc / 3600000ULL);
    m->uas_acc %= 3600000ULL;
    m->mwh += (uint32_t)(m->uws_acc / 3600000ULL);
    m->uws_acc %= 3600000ULL;
  }
}

void meter_get_snapshot_100ms(MeterEngine_t *m, MeterSnapshot_t *out) {
  if (!m || !m->cfg || !out) return;
  memset(out, 0, sizeof(*out));

  uint16_t v_mv = m->last_v_mv;
  int32_t  i_ma = m->last_i_ma;
  if (m->win_cnt > 0U) {
    v_mv = (uint16_t)(m->v_sum_mv / (int64_t)m->win_cnt);
    i_ma = (int32_t)(m->i_sum_ma / (int64_t)m->win_cnt);
    m->v_sum_mv = 0;
    m->i_sum_ma = 0;
    m->win_cnt = 0U;
  }

  uint32_t abs_i = abs_u32(i_ma);
  int32_t p_mw = (int32_t)(((int64_t)v_mv * (int64_t)i_ma) / 1000LL);

  out->voltage_mv = v_mv;
  out->current_ma = i_ma;
  out->power_mw = p_mw;
  out->temp_01c = m->last_temp_01c;
  out->mah = m->mah;
  out->mwh = m->mwh;

  /* Statistics snapshot */
  out->v_min_mv = m->v_min_mv;
  out->v_max_mv = m->v_max_mv;
  out->i_max_ma = m->i_max_ma;
  out->p_max_mw = m->p_max_mw;
  out->p_avg_mw = (m->stat_cnt > 0U) ? (uint32_t)(m->p_sum_mw / (uint64_t)m->stat_cnt) : 0U;
  out->t_max_01c = m->t_max_01c;
  out->session_s = m->session_ms / 1000U;

  out->is_null = (abs_i < 10U);
  if (out->is_null) {
    out->dir = METER_DIR_NONE;
    out->status_flags |= METER_FLAG_DEADBAND_NULL;
    out->r_load_mohm = 0U;
  } else {
    uint64_t r = ((uint64_t)v_mv * 1000ULL) / (uint64_t)abs_i;
    out->r_load_mohm = (r > 9999999ULL) ? 9999999U : (uint32_t)r;
    if (i_ma > 0) {
      out->dir = METER_DIR_FWD;
    } else {
      out->dir = METER_DIR_REV;
      out->status_flags |= METER_FLAG_REV_CURRENT;
    }
  }

  /* Hysteresis alerts */
  if (v_mv >= m->cfg->ovp_mv) {
    m->ov_active = true;
  } else if (v_mv + 500U <= m->cfg->ovp_mv) {
    m->ov_active = false;
  }

  if (abs_i >= m->cfg->ocp_ma) {
    m->oc_active = true;
  } else if (abs_i + 500U <= m->cfg->ocp_ma) {
    m->oc_active = false;
  }

  if (m->last_temp_01c >= m->cfg->otp_01c) {
    m->ot_active = true;
  } else if (m->last_temp_01c + 20 <= m->cfg->otp_01c) {
    m->ot_active = false;
  }

  if (m->ov_active) out->status_flags |= METER_FLAG_OV;
  if (m->oc_active) out->status_flags |= METER_FLAG_OC;
  if (m->ot_active) out->status_flags |= METER_FLAG_OT;
  if (m->ina_err_cnt >= 3U) out->status_flags |= METER_FLAG_ERR_INA226;
  if (m->lm75_err_cnt >= 3U) out->status_flags |= METER_FLAG_ERR_LM75;

  if (m->oc_active) {
    out->badge_code = METER_BADGE_OC;
  } else if (m->ov_active) {
    out->badge_code = METER_BADGE_OV;
  } else if (m->ot_active) {
    out->badge_code = METER_BADGE_OT;
  } else {
    out->badge_code = METER_BADGE_NONE;
  }

  if (m->ina_err_cnt >= 3U || m->lm75_err_cnt >= 3U ||
      v_mv > 36000U || abs_i > 80000U || m->last_temp_01c > 800) {
    out->ui_state = METER_STATE_ERR;
  } else if (m->ov_active || m->oc_active || m->ot_active) {
    out->ui_state = METER_STATE_CAU;
  } else {
    out->ui_state = METER_STATE_RUN;
  }

  if (m->cfg->vp_max_mv > m->cfg->vp_min_mv) {
    if (v_mv <= m->cfg->vp_min_mv) {
      out->vp_pct = 0U;
    } else if (v_mv >= m->cfg->vp_max_mv) {
      out->vp_pct = 100U;
    } else {
      out->vp_pct = (uint8_t)(((uint32_t)(v_mv - m->cfg->vp_min_mv) * 100U) /
                              (uint32_t)(m->cfg->vp_max_mv - m->cfg->vp_min_mv));
    }
  } else {
    out->vp_pct = 0U;
  }
}
