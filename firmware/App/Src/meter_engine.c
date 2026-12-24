#include "meter_engine.h"
#include <string.h>

static uint32_t abs_u32(int32_t v) {
  return (v < 0) ? (uint32_t)(0U - (uint32_t)v) : (uint32_t)v;
}

/* Tiny 64-by-32 unsigned division to avoid pulling 694B __udivmoddi4 from libgcc */
static uint64_t udiv64_32(uint64_t n, uint32_t d) {
  uint64_t q = 0ULL;
  uint64_t r = 0ULL;
  for (int i = 63; i >= 0; i--) {
    r = (r << 1U) | ((n >> (uint32_t)i) & 1ULL);
    if (r >= (uint64_t)d) {
      r -= (uint64_t)d;
      q |= (1ULL << (uint32_t)i);
    }
  }
  return q;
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
  uint32_t v_raw_mv = ((uint32_t)bus_raw * 5U) >> 2U;
  uint64_t v_num = (uint64_t)v_raw_mv * (uint64_t)m->cfg->v_gain_ppm;
  int32_t v_cal = (int32_t)udiv64_32(v_num, 1000000U) + m->cfg->v_offset_mv;
  if (v_cal < 0) v_cal = 0;
  if (v_cal > 65535) v_cal = 65535;
  uint16_t v_mv = (uint16_t)v_cal;

  /* Shunt voltage: 2.5 uV/LSB -> I_ma = (shunt_raw * 2500 / shunt_uohm) */
  uint32_t shunt_uohm = (m->cfg->shunt_uohm == 0U) ? 500U : m->cfg->shunt_uohm;
  uint32_t s_abs = abs_u32((int32_t)shunt_raw);
  uint64_t i_num = (uint64_t)s_abs * 2500ULL * (uint64_t)m->cfg->i_gain_ppm;
  uint32_t i_mag = (uint32_t)udiv64_32(udiv64_32(i_num, shunt_uohm), 1000000U);
  int32_t i_cal = ((shunt_raw < 0) ? -(int32_t)i_mag : (int32_t)i_mag) + m->cfg->i_offset_ma;
  int32_t i_ma = i_cal;

  m->last_v_mv = v_mv;
  m->last_i_ma = i_ma;
  m->v_sum_mv += v_mv;
  m->i_sum_ma += i_ma;
  m->win_cnt++;

  uint32_t abs_i = abs_u32(i_ma);
  uint32_t abs_p_mw = (uint32_t)udiv64_32((uint64_t)v_mv * (uint64_t)abs_i, 1000U);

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
    m->uws_acc += (uint64_t)abs_p_mw * (uint64_t)dt_ms;
    if (m->uas_acc >= 3600000ULL) {
      uint32_t dm = (uint32_t)udiv64_32(m->uas_acc, 3600000U);
      m->mah += dm;
      m->uas_acc -= (uint64_t)dm * 3600000ULL;
    }
    if (m->uws_acc >= 3600000ULL) {
      uint32_t dw = (uint32_t)udiv64_32(m->uws_acc, 3600000U);
      m->mwh += dw;
      m->uws_acc -= (uint64_t)dw * 3600000ULL;
    }
  }
}

void meter_get_snapshot_100ms(MeterEngine_t *m, MeterSnapshot_t *out) {
  if (!m || !m->cfg || !out) return;
  memset(out, 0, sizeof(*out));

  uint16_t v_mv = m->last_v_mv;
  int32_t  i_ma = m->last_i_ma;
  if (m->win_cnt > 0U) {
    v_mv = (uint16_t)udiv64_32((uint64_t)m->v_sum_mv, m->win_cnt);
    if (m->i_sum_ma < 0) {
      i_ma = -(int32_t)udiv64_32((uint64_t)(-m->i_sum_ma), m->win_cnt);
    } else {
      i_ma = (int32_t)udiv64_32((uint64_t)m->i_sum_ma, m->win_cnt);
    }
    m->v_sum_mv = 0;
    m->i_sum_ma = 0;
    m->win_cnt = 0U;
  }

  uint32_t abs_i = abs_u32(i_ma);
  uint32_t abs_p = (uint32_t)udiv64_32((uint64_t)v_mv * (uint64_t)abs_i, 1000U);
  int32_t p_mw = (i_ma < 0) ? -(int32_t)abs_p : (int32_t)abs_p;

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
  out->p_avg_mw = (m->stat_cnt > 0U) ? (uint32_t)udiv64_32(m->p_sum_mw, m->stat_cnt) : 0U;
  out->t_max_01c = m->t_max_01c;
  out->session_s = m->session_ms / 1000U;

  out->is_null = (abs_i < 10U);
  if (out->is_null) {
    out->dir = METER_DIR_NONE;
    out->status_flags |= METER_FLAG_DEADBAND_NULL;
    out->r_load_mohm = 0U;
  } else {
    uint32_t r = ((uint32_t)v_mv * 1000U) / abs_i;
    out->r_load_mohm = (r > 9999999U) ? 9999999U : r;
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

  if (m->cfg->uvp_mv == 0U) {
    m->uv_active = false;
  } else if (v_mv <= m->cfg->uvp_mv) {
    m->uv_active = true;
  } else if (v_mv >= (uint32_t)m->cfg->uvp_mv + 500U) {
    m->uv_active = false;
  }

  if (abs_i >= m->cfg->ocp_ma) {
    m->oc_active = true;
  } else if (abs_i + 500U <= m->cfg->ocp_ma) {
    m->oc_active = false;
  }

  if (m->cfg->opp_mw == 0U) {
    m->op_active = false;
  } else {
    uint32_t op_hyst = (m->cfg->opp_mw >= 20000U) ? 1000U : (m->cfg->opp_mw / 20U);
    if (abs_p >= m->cfg->opp_mw) {
      m->op_active = true;
    } else if (abs_p + op_hyst <= m->cfg->opp_mw) {
      m->op_active = false;
    }
  }

  if (m->last_temp_01c >= m->cfg->otp_01c) {
    m->ot_active = true;
  } else if (m->last_temp_01c + 20 <= m->cfg->otp_01c) {
    m->ot_active = false;
  }

  if (m->ov_active) out->status_flags |= METER_FLAG_OV;
  if (m->uv_active) out->status_flags |= METER_FLAG_UV;
  if (m->oc_active) out->status_flags |= METER_FLAG_OC;
  if (m->op_active) out->status_flags |= METER_FLAG_OP;
  if (m->ot_active) out->status_flags |= METER_FLAG_OT;
  if (m->ina_err_cnt >= 3U) out->status_flags |= METER_FLAG_ERR_INA226;
  if (m->lm75_err_cnt >= 3U) out->status_flags |= METER_FLAG_ERR_LM75;

  if (m->oc_active) {
    out->badge_code = METER_BADGE_OC;
  } else if (m->op_active) {
    out->badge_code = METER_BADGE_OP;
  } else if (m->ov_active) {
    out->badge_code = METER_BADGE_OV;
  } else if (m->uv_active) {
    out->badge_code = METER_BADGE_UV;
  } else if (m->ot_active) {
    out->badge_code = METER_BADGE_OT;
  } else {
    out->badge_code = METER_BADGE_NONE;
  }

  if (m->ina_err_cnt >= 3U || m->lm75_err_cnt >= 3U ||
      v_mv > 36000U || abs_i > 80000U || m->last_temp_01c > 800) {
    out->ui_state = METER_STATE_ERR;
  } else if (m->ov_active || m->uv_active || m->oc_active || m->op_active || m->ot_active) {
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

bool meter_should_buzz(uint16_t status_flags, uint8_t ui_state, uint8_t buzzer_flags) {
  if ((buzzer_flags & BUZ_DIS_ALL) != 0U) return false;
  if (ui_state == METER_STATE_ERR && (buzzer_flags & BUZ_DIS_ERR) == 0U) return true;
  if ((status_flags & METER_FLAG_OV) != 0U && (buzzer_flags & BUZ_DIS_OV) == 0U) return true;
  if ((status_flags & METER_FLAG_UV) != 0U && (buzzer_flags & BUZ_DIS_UV) == 0U) return true;
  if ((status_flags & METER_FLAG_OC) != 0U && (buzzer_flags & BUZ_DIS_OC) == 0U) return true;
  if ((status_flags & METER_FLAG_OP) != 0U && (buzzer_flags & BUZ_DIS_OP) == 0U) return true;
  if ((status_flags & METER_FLAG_OT) != 0U && (buzzer_flags & BUZ_DIS_OT) == 0U) return true;
  return false;
}
