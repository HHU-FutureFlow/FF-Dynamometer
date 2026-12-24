use crate::app::{fmt_bytes, fmt_duration, Action, App, ChartPt, FieldId, Hit, ViewId, MANUAL_CMDS};
use crate::gfx::{Gfx, Icon, Rect, Rgba, Theme};
use crate::updater;

mod flags {
    pub const OV: u16 = 1 << 0;
    pub const OC: u16 = 1 << 1;
    pub const OT: u16 = 1 << 2;
    pub const ERR_INA226: u16 = 1 << 3;
    pub const ERR_LM75: u16 = 1 << 4;
    pub const ERR_FLASH: u16 = 1 << 5;
    pub const LOG_ACTIVE: u16 = 1 << 6;
    #[allow(dead_code)]
    pub const USB_STREAM: u16 = 1 << 7;
    pub const REV_CURRENT: u16 = 1 << 8;
    pub const DEADBAND_NULL: u16 = 1 << 9;
    pub const DISPLAY_HOLD: u16 = 1 << 10;
    pub const LOG_PAUSED: u16 = 1 << 11;
    pub const UV: u16 = 1 << 12;
    pub const OP: u16 = 1 << 13;
}

/// Exact RGB565 -> sRGB palette mirrored from firmware `st7789.h`.
mod lcd_col {
    use crate::gfx::Rgba;
    pub const BLACK: Rgba = Rgba::hex(0x000000, 1.0);
    pub const WHITE: Rgba = Rgba::hex(0xFFFFFF, 1.0);
    pub const NAVY_FILL: Rgba = Rgba::hex(0x081421, 1.0);   // 0x08A4
    pub const CARD_FILL: Rgba = Rgba::hex(0x080C19, 1.0);   // 0x0863
    pub const TILE_FILL: Rgba = Rgba::hex(0x102842, 1.0);   // 0x1148
    pub const TILE_EDGE: Rgba = Rgba::hex(0x5A86BD, 1.0);   // 0x5C37
    pub const GRID_DARK: Rgba = Rgba::hex(0x212829, 1.0);   // 0x2145
    pub const ORANGE: Rgba = Rgba::hex(0xFF9A00, 1.0);      // 0xFCC0
    pub const ORANGE_DIM: Rgba = Rgba::hex(0x946100, 1.0);  // 0x9300
    pub const GREEN: Rgba = Rgba::hex(0x29E76B, 1.0);       // 0x2F2D
    pub const BLUE: Rgba = Rgba::hex(0x3A9EFF, 1.0);        // 0x3CFF
    pub const CYAN: Rgba = Rgba::hex(0x3ACEFF, 1.0);        // 0x3E7F
    pub const YELLOW: Rgba = Rgba::hex(0xFFD600, 1.0);      // 0xFEA0
    pub const AMBER: Rgba = Rgba::hex(0xFFA600, 1.0);       // 0xFD20
    pub const RED: Rgba = Rgba::hex(0xFF3D31, 1.0);         // 0xF9E6
    pub const PURPLE: Rgba = Rgba::hex(0xB579FF, 1.0);      // 0xB3DF
    pub const DIM_GRAY: Rgba = Rgba::hex(0xBDBEBD, 1.0);    // 0xBDF7
    pub const MUTED_GRAY: Rgba = Rgba::hex(0x737573, 1.0);  // 0x73AE
}

const TITLE_H: f32 = 44.0;
const SIDEBAR_W: f32 = 220.0;

pub fn render(app: &mut App, g: &mut Gfx) {
    let t = if app.dark { Theme::dark() } else { Theme::light() };
    let w = g.width;
    let h = g.height;
    let modal_a = app.connect_modal_spring.value.max(app.modal_spring.value).clamp(0.0, 1.0);
    app.hits.clear();

    if modal_a <= 0.01 {
        g.clear_blur_cache();
        g.begin(t.bg_app);
        draw_main_scene(app, g, &t, w, h);
        if app.port_menu_spring.value > 0.01 {
            draw_port_popover(app, g, &t, w);
        }
        if app.update_popup_spring.value > 0.01 {
            draw_update_popup(app, g, &t, w);
        }
        draw_toasts(app, g, &t, w, h);
        g.end();
        return;
    }

    // Build real Gaussian frosted-glass snapshot before opening the main frame
    let cache_key = ((g.pixel_w as u64) << 32)
        ^ ((g.pixel_h as u64) << 12)
        ^ ((app.view as u64) << 4)
        ^ ((u64::from(app.dark)) << 1)
        ^ u64::from(app.connected);
    g.ensure_frosted_bg(cache_key, |bg| {
        bg.begin(t.bg_app);
        draw_main_scene(app, bg, &t, w, h);
    });

    g.begin(t.bg_app);
    if modal_a < 0.99 {
        draw_main_scene(app, g, &t, w, h);
    }
    g.draw_frosted_cached(modal_a);
    // Frosted glass tint veil
    g.fill_rect(
        Rect::new(0.0, 0.0, w, h),
        if t.dark {
            Rgba(0.05, 0.06, 0.09, 0.42 * modal_a)
        } else {
            Rgba(0.95, 0.97, 1.00, 0.42 * modal_a)
        },
    );

    if app.modal_spring.value > 0.01 {
        draw_clear_modal(app, g, &t, w, h);
    }
    if app.connect_modal_spring.value > 0.01 {
        draw_connect_modal(app, g, &t, w, h);
    }
    if app.update_popup_spring.value > 0.01 {
        draw_update_popup(app, g, &t, w);
    }
    draw_toasts(app, g, &t, w, h);
    g.end();
}

fn draw_main_scene(app: &mut App, g: &mut Gfx, t: &Theme, w: f32, h: f32) {
    if t.dark {
        g.fill_round_gradient(
            Rect::new(SIDEBAR_W, TITLE_H, w - SIDEBAR_W, 180.0),
            0.0,
            SIDEBAR_W,
            TITLE_H,
            SIDEBAR_W,
            TITLE_H + 180.0,
            t.accent.with_a(0.045),
            t.bg_app.with_a(0.0),
        );
    }

    draw_titlebar(app, g, t, w);
    draw_sidebar(app, g, t, h);

    let ws = Rect::new(SIDEBAR_W, TITLE_H, (w - SIDEBAR_W).max(100.0), (h - TITLE_H).max(100.0));
    let enter = app.view_enter.value.clamp(0.0, 1.0);
    let slide_y = (1.0 - enter) * 16.0 * app.view_dir;
    g.push_clip(ws);
    g.set_translate(0.0, slide_y);
    let inner = ws.inset(16.0);
    match app.view {
        ViewId::Live => draw_live(app, g, t, inner),
        ViewId::Logs => draw_logs(app, g, t, inner),
        ViewId::Config => draw_config(app, g, t, inner),
        ViewId::Ota => draw_ota(app, g, t, inner),
        ViewId::Console => draw_console(app, g, t, inner),
    }
    g.set_translate(0.0, 0.0);
    g.pop_clip();
}

fn push_hit(app: &mut App, rect: Rect, action: Action, key: u32) {
    app.hits.push(Hit { rect, action, key });
}

fn draw_button(
    app: &mut App,
    g: &mut Gfx,
    t: &Theme,
    r: Rect,
    label: &str,
    action: Action,
    key: u32,
    style: u8, // 0=neutral, 1=primary, 2=danger-outline, 3=danger, 4=active-soft
    enabled: bool,
) {
    let hovered = enabled && app.hover_key == key;
    let pressed = enabled && app.pressed_key == key;
    let rr = if pressed { r.inset(0.8) } else { r };
    let (bg, border, fg) = match style {
        1 => (
            if hovered { t.accent_hover } else { t.accent },
            t.accent,
            Rgba::hex(0xFFFFFF, if enabled { 1.0 } else { 0.55 }),
        ),
        2 => (
            if hovered { t.err_bg } else { Rgba(0.0, 0.0, 0.0, 0.0) },
            t.err.with_a(0.45),
            t.err,
        ),
        3 => (
            if hovered { Rgba::hex(0xDC2626, 1.0) } else { Rgba::hex(0xEF4444, 1.0) },
            Rgba::hex(0xDC2626, 1.0),
            Rgba::hex(0xFFFFFF, 1.0),
        ),
        4 => (t.accent_soft, t.accent.with_a(0.45), t.accent),
        _ => (
            if hovered { t.bg_hover } else { t.bg_surface },
            t.border_strong,
            t.text,
        ),
    };
    let alpha = if enabled { 1.0 } else { 0.42 };
    g.fill_round(rr, 7.0, bg.with_a(bg.3 * alpha));
    if style != 1 && style != 3 {
        g.stroke_round(rr.inset(0.5), 7.0, border.with_a(border.3 * alpha), 1.0);
    }
    g.text(label, rr, 11.5, 2, false, 1, fg.with_a(fg.3 * alpha));
    if enabled {
        push_hit(app, r, action, key);
    }
}

fn draw_toggle(app: &mut App, g: &mut Gfx, t: &Theme, cx: f32, cy: f32, pos: f32, action: Action, key: u32) {
    draw_toggle_en(app, g, t, cx, cy, pos, action, key, true);
}

fn draw_toggle_en(
    app: &mut App,
    g: &mut Gfx,
    t: &Theme,
    cx: f32,
    cy: f32,
    pos: f32,
    action: Action,
    key: u32,
    enabled: bool,
) {
    let alpha = if enabled { 1.0 } else { 0.42 };
    let r = Rect::new(cx, cy - 10.0, 38.0, 20.0);
    let track = t.bg_surface_2.lerp(t.accent, pos);
    g.fill_round(r, 10.0, track.with_a(track.3 * alpha));
    let brd = t.border_strong.lerp(t.accent, pos);
    g.stroke_round(r.inset(0.5), 10.0, brd.with_a(brd.3 * alpha), 1.0);
    let kx = r.x + 10.0 + pos * 18.0;
    g.fill_circle(kx, cy + 0.8, 7.5, Rgba(0.0, 0.0, 0.0, 0.18 * alpha));
    g.fill_circle(kx, cy, 7.2, Rgba::hex(0xFFFFFF, alpha));
    if enabled {
        push_hit(app, r.inset(-4.0), action, key);
    }
}

fn draw_field(
    app: &mut App,
    g: &mut Gfx,
    t: &Theme,
    r: Rect,
    fid: FieldId,
    placeholder: &str,
    mono: bool,
    align: u8,
    key: u32,
) {
    let focused = app.active_field == Some(fid);
    let hovered = app.hover_key == key;
    if focused {
        g.stroke_round(r.inset(-1.5), 8.0, t.accent.with_a(0.32), 3.0);
    }
    g.fill_round(r, 6.5, if focused { t.bg_surface } else { t.bg_surface_2 });
    g.stroke_round(
        r.inset(0.5),
        6.5,
        if focused { t.accent } else if hovered { t.border_strong } else { t.border },
        1.0,
    );
    let val = app.field(fid).to_string();
    let pad = Rect::new(r.x + 8.0, r.y, (r.w - 16.0).max(4.0), r.h);
    if val.is_empty() && !focused {
        g.text(placeholder, pad, 11.5, 0, mono, align, t.text_dim);
    } else {
        let disp = if focused && app.caret_blink < 0.55 {
            format!("{val}│")
        } else {
            val
        };
        g.text(&disp, pad, 11.5, 0, mono, align, t.text);
    }
    push_hit(app, r, Action::FocusField(fid), key);
}

fn titlebar_pill_layout(w: f32) -> (Rect, Rect) {
    let gap = 8.0;
    let chip_w = 90.0;
    let pill_w = 408.0_f32.min((w - 340.0 - gap - chip_w).max(260.0));
    let group_w = pill_w + gap + chip_w;
    let max_x = (w - 144.0 - group_w).max(188.0);
    let group_x = ((w - group_w) * 0.5).clamp(188.0, max_x);
    let pill = Rect::new(group_x, 6.0, pill_w, 32.0);
    let chip = Rect::new(pill.x + pill.w + gap, 6.0, chip_w, 32.0);
    (pill, chip)
}

fn draw_titlebar(app: &mut App, g: &mut Gfx, t: &Theme, w: f32) {
    g.fill_rect(Rect::new(0.0, 0.0, w, TITLE_H), t.bg_chrome);
    g.draw_line(0.0, TITLE_H - 0.5, w, TITLE_H - 0.5, t.border, 1.0);

    // Brand glyph + wordmark
    let glyph = Rect::new(14.0, 10.0, 24.0, 24.0);
    g.fill_round_gradient(
        glyph,
        7.0,
        glyph.x,
        glyph.y,
        glyph.x + 24.0,
        glyph.y + 24.0,
        t.accent,
        Rgba::hex(0x1D4ED8, 1.0),
    );
    g.draw_icon(Icon::Bolt, glyph.x + 12.0, glyph.y + 12.0, 14.0, Rgba::hex(0xFFFFFF, 1.0), 1.8);
    g.text("FF-PowerMeter", Rect::new(46.0, 0.0, 160.0, TITLE_H), 12.5, 3, false, 0, t.text);

    // Prominent floating center connection pill + unified adjacent status chip
    let (pill, chip_r) = titlebar_pill_layout(w);
    if !app.connected {
        g.fill_round(pill.inset(-2.0), 18.0, t.accent.with_a(0.11));
    }
    g.fill_round(pill, 16.0, t.bg_surface);
    g.stroke_round(
        pill.inset(0.5),
        16.0,
        if app.connected { t.ok.with_a(0.45) } else { t.accent.with_a(0.55) },
        1.25,
    );

    // Pulsing online LED
    let dot_x = pill.x + 15.0;
    let dot_y = pill.y + 16.0;
    if app.connected {
        let pulse = app.pulse_phase.sin() * 0.5 + 0.5;
        g.fill_circle(dot_x, dot_y, 5.2 + pulse * 3.5, t.ok.with_a(0.20 + pulse * 0.14));
        g.fill_circle(dot_x, dot_y, 3.8, t.ok);
    } else {
        g.fill_circle(dot_x, dot_y, 5.0, t.accent_soft);
        g.fill_circle(dot_x, dot_y, 3.4, t.accent);
    }

    // Port selector button
    let port_r = Rect::new(pill.x + 26.0, pill.y + 2.0, pill.w - 134.0, 28.0);
    let port_txt = app
        .ports
        .get(app.selected_port)
        .map(|p| {
            if p.is_likely_device {
                format!("★ {}", p.friendly_name)
            } else {
                p.friendly_name.clone()
            }
        })
        .unwrap_or_else(|| "未检测到设备".into());
    if app.hover_key == 100 {
        g.fill_round(port_r, 12.0, t.bg_hover.with_a(0.65));
    }
    g.text(
        &port_txt,
        Rect::new(port_r.x + 6.0, port_r.y, port_r.w - 22.0, port_r.h),
        12.0,
        2,
        false,
        0,
        if app.ports.is_empty() { t.text_dim } else { t.text },
    );
    g.draw_icon(Icon::Chevron, port_r.x + port_r.w - 10.0, port_r.y + 14.0, 9.5, t.text_muted, 1.6);
    push_hit(app, port_r, Action::PortDropdown, 100);

    // Refresh button
    let ref_r = Rect::new(pill.x + pill.w - 104.0, pill.y + 4.0, 24.0, 24.0);
    if app.hover_key == 101 {
        g.fill_circle(ref_r.x + 12.0, ref_r.y + 12.0, 12.0, t.bg_hover);
    }
    g.draw_icon(Icon::Refresh, ref_r.x + 12.0, ref_r.y + 12.0, 13.0, t.text_muted, 1.5);
    push_hit(app, ref_r, Action::RefreshPorts, 101);

    // Divider
    g.draw_line(pill.x + pill.w - 76.0, pill.y + 8.0, pill.x + pill.w - 76.0, pill.y + 24.0, t.border_strong, 1.0);

    // Connect pill action
    let conn_r = Rect::new(pill.x + pill.w - 70.0, pill.y + 4.0, 66.0, 24.0);
    let conn_bg = if app.connected {
        if app.hover_key == 102 { t.bg_hover } else { t.bg_surface_2 }
    } else if app.hover_key == 102 {
        t.accent_hover
    } else {
        t.accent
    };
    g.fill_round(conn_r, 12.0, conn_bg);
    g.text(
        if app.connected { "断开" } else { "连接" },
        conn_r,
        11.5,
        2,
        false,
        1,
        if app.connected { t.text } else { Rgba::hex(0xFFFFFF, 1.0) },
    );
    push_hit(app, conn_r, Action::ToggleConnect, 102);

    // Read-only status capsule right beside the connection pill (在线 / 离线)
    if app.connected {
        g.fill_round(chip_r.inset(-2.0), 18.0, t.ok.with_a(0.09));
    }
    g.fill_round(chip_r, 16.0, t.bg_surface);
    g.stroke_round(
        chip_r.inset(0.5),
        16.0,
        if app.connected { t.ok.with_a(0.45) } else { t.border_strong },
        1.25,
    );
    if app.connected {
        let pulse = app.pulse_phase.sin() * 0.5 + 0.5;
        g.fill_circle(chip_r.x + 15.0, chip_r.y + 16.0, 4.8 + pulse * 2.4, t.ok.with_a(0.18 + pulse * 0.12));
        g.fill_circle(chip_r.x + 15.0, chip_r.y + 16.0, 3.4, t.ok);
    } else {
        g.fill_circle(chip_r.x + 15.0, chip_r.y + 16.0, 4.8, t.bg_surface_2);
        g.fill_circle(chip_r.x + 15.0, chip_r.y + 16.0, 3.2, t.text_dim);
    }
    g.text(
        if app.connected { "在线" } else { "离线" },
        Rect::new(chip_r.x + 24.0, chip_r.y, chip_r.w - 34.0, chip_r.h),
        11.5,
        2,
        false,
        1,
        if app.connected { t.ok } else { t.text_muted },
    );

    // Native-style window controls
    let ctrls = [
        (w - 132.0, Icon::Min, Action::WinMin, 10u32, false),
        (w - 88.0, Icon::Max, Action::WinMax, 11u32, false),
        (w - 44.0, Icon::Close, Action::WinClose, 12u32, true),
    ];
    for (x, icon, act, key, is_close) in ctrls {
        let r = Rect::new(x, 0.0, 44.0, TITLE_H - 1.0);
        let hov = app.hover_key == key;
        if hov {
            g.fill_rect(r, if is_close { Rgba::hex(0xE11D48, 1.0) } else { t.bg_hover });
        }
        let ic = if hov {
            if is_close { Rgba::hex(0xFFFFFF, 1.0) } else { t.text }
        } else {
            t.text_muted
        };
        g.draw_icon(icon, r.x + r.w * 0.5, r.y + r.h * 0.5, 12.0, ic, 1.4);
        push_hit(app, r, act, key);
    }
}

fn draw_sidebar(app: &mut App, g: &mut Gfx, t: &Theme, h: f32) {
    g.fill_rect(Rect::new(0.0, TITLE_H, SIDEBAR_W, h - TITLE_H), t.bg_sidebar);
    g.draw_line(SIDEBAR_W - 0.5, TITLE_H, SIDEBAR_W - 0.5, h, t.border, 1.0);

    // Spring-animated active pill
    let nav_top = TITLE_H + 14.0;
    let nav_h = 38.0;
    let nav_pitch = 42.0;
    let ind_y = nav_top + app.nav_spring.value * nav_pitch;
    let ind_r = Rect::new(12.0, ind_y, SIDEBAR_W - 24.0, nav_h);
    g.fill_round(ind_r, 9.0, t.accent_soft);
    g.stroke_round(ind_r.inset(0.5), 9.0, t.accent.with_a(0.24), 1.0);
    g.fill_round(Rect::new(12.0, ind_y + 10.0, 3.0, nav_h - 20.0), 1.5, t.accent);

    let icons = [Icon::Activity, Icon::History, Icon::Sliders, Icon::Upload, Icon::Terminal];
    let has_upd = app.host_check.as_ref().is_some_and(|c| !c.up_to_date)
        || app.fw_check.as_ref().is_some_and(|c| c.update_available);
    for (idx, vid) in ViewId::ALL.iter().enumerate() {
        let r = Rect::new(12.0, nav_top + idx as f32 * nav_pitch, SIDEBAR_W - 24.0, nav_h);
        let active = app.view == *vid;
        let hov = app.hover_key == 20 + idx as u32;
        if hov && !active {
            g.fill_round(r, 9.0, t.bg_hover.with_a(0.55));
        }
        let col = if active { t.accent } else if hov { t.text } else { t.text_muted };
        g.draw_icon(icons[idx], r.x + 20.0, r.y + nav_h * 0.5, 15.0, col, 1.6);
        g.text(
            vid.label(),
            Rect::new(r.x + 38.0, r.y, r.w - 52.0, r.h),
            12.5,
            if active { 2 } else { 1 },
            false,
            0,
            col,
        );
        if *vid == ViewId::Ota && has_upd {
            g.fill_circle(r.x + r.w - 13.0, r.y + nav_h * 0.5, 3.8, t.accent);
        }
        push_hit(app, r, Action::Nav(*vid), 20 + idx as u32);
    }

    // Bottom section divider & device status card
    let theme_r = Rect::new(12.0, h - 46.0, SIDEBAR_W - 24.0, 34.0);
    let ver_r = Rect::new(12.0, h - 86.0, SIDEBAR_W - 24.0, 32.0);
    let dc_r = Rect::new(12.0, h - 210.0, SIDEBAR_W - 24.0, 114.0);
    g.draw_line(16.0, dc_r.y - 12.0, SIDEBAR_W - 16.0, dc_r.y - 12.0, t.border, 1.0);
    g.fill_round(dc_r, 10.0, t.bg_surface);
    g.stroke_round(dc_r.inset(0.5), 10.0, t.border, 1.0);
    g.text("设备状态", Rect::new(dc_r.x + 12.0, dc_r.y + 7.0, 90.0, 18.0), 10.5, 2, false, 0, t.text_muted);
    g.fill_circle(dc_r.x + dc_r.w - 14.0, dc_r.y + 16.0, 3.2, if app.connected { t.ok } else { t.text_dim.with_a(0.6) });
    g.draw_line(dc_r.x + 12.0, dc_r.y + 29.0, dc_r.x + dc_r.w - 12.0, dc_r.y + 29.0, t.border.with_a(0.65), 1.0);
    let info = app.device_info.as_ref();
    let rows = [
        ("固件", info.map(|i| i.fw_version.clone()).unwrap_or_else(|| "--".into())),
        ("引导", info.map(|i| i.bl_version.clone()).unwrap_or_else(|| "--".into())),
        ("存储", info.map(|i| if i.flash_ok { "正常" } else { "异常" }.into()).unwrap_or_else(|| "--".into())),
        ("日志", info.map(|i| i.log_count.to_string()).unwrap_or_else(|| "--".into())),
    ];
    for (i, (k, v)) in rows.iter().enumerate() {
        let yy = dc_r.y + 34.0 + i as f32 * 18.5;
        g.text(k, Rect::new(dc_r.x + 12.0, yy, 50.0, 18.0), 11.0, 0, false, 0, t.text_dim);
        g.text(v, Rect::new(dc_r.x + 62.0, yy, dc_r.w - 74.0, 18.0), 11.0, 2, true, 2, t.text);
    }

    // Version chip
    let v_hov = app.hover_key == 30;
    g.fill_round(ver_r, 8.0, if v_hov { t.bg_hover } else { t.bg_surface });
    g.stroke_round(ver_r.inset(0.5), 8.0, if has_upd { t.accent.with_a(0.4) } else { t.border }, 1.0);
    g.text(
        &format!("v{}", updater::SHELL_VERSION),
        Rect::new(ver_r.x + 12.0, ver_r.y, 76.0, ver_r.h),
        11.0,
        2,
        true,
        0,
        t.text_muted,
    );
    g.text(
        if has_upd { "有新版本" } else { "检查更新" },
        Rect::new(ver_r.x + 92.0, ver_r.y, ver_r.w - 104.0, ver_r.h),
        10.5,
        if has_upd { 2 } else { 0 },
        false,
        2,
        if has_upd { t.accent } else { t.text_dim },
    );
    push_hit(app, ver_r, Action::Nav(ViewId::Ota), 30);

    // Theme button
    let t_hov = app.hover_key == 31;
    let tbg = if t_hov { t.bg_hover } else { t.bg_surface };
    g.fill_round(theme_r, 8.0, tbg);
    g.stroke_round(theme_r.inset(0.5), 8.0, t.border, 1.0);
    if t.dark {
        g.draw_icon(Icon::Sun, theme_r.x + 20.0, theme_r.y + 17.0, 13.5, t.text_muted, 1.5);
    } else {
        g.draw_moon_with_bg(theme_r.x + 20.0, theme_r.y + 17.0, 13.5, t.text_muted, tbg);
    }
    g.text(
        if t.dark { "浅色模式" } else { "深色模式" },
        Rect::new(theme_r.x + 36.0, theme_r.y, theme_r.w - 48.0, theme_r.h),
        11.5,
        1,
        false,
        0,
        t.text_muted,
    );
    push_hit(app, theme_r, Action::ToggleTheme, 31);
}

fn collect_firmware_alarms(app: &App) -> (Vec<&'static str>, bool) {
    let mut items = Vec::new();
    let mut severe = false;
    if !app.connected {
        return (items, severe);
    }
    let Some(s) = app.latest_live.as_ref() else {
        return (items, severe);
    };
    let fl = s.flags;
    if fl & flags::ERR_INA226 != 0 {
        items.push("INA226 通信异常");
        severe = true;
    }
    if fl & flags::ERR_LM75 != 0 {
        items.push("LM75BD 通信异常");
        severe = true;
    }
    if fl & flags::ERR_FLASH != 0 || app.device_info.as_ref().is_some_and(|d| !d.flash_ok) {
        items.push("Flash 异常");
        severe = true;
    }
    if s.voltage_v > 36.0 {
        items.push("过压硬上限 (>36V)");
        severe = true;
    }
    if s.current_a.abs() > 80.0 {
        items.push("过流硬上限 (>80A)");
        severe = true;
    }
    if s.temp_c > 80.0 {
        items.push("过温硬上限 (>80°C)");
        severe = true;
    }
    if fl & flags::OV != 0 {
        items.push("过压报警 (OV)");
    }
    if fl & flags::UV != 0 {
        items.push("欠压报警 (UV)");
    }
    if fl & flags::OC != 0 {
        items.push("过流报警 (OC)");
    }
    if fl & flags::OP != 0 {
        items.push("过功率报警 (OP)");
    }
    if fl & flags::OT != 0 {
        items.push("过温报警 (OT)");
    }
    if items.is_empty() && s.ui_state == 2 {
        items.push("固件故障 (ERR)");
        severe = true;
    }
    (items, severe)
}

fn draw_live(app: &mut App, g: &mut Gfx, t: &Theme, area: Rect) {
    let gap = 12.0;
    let lcd_w = 280.0_f32.min(area.w * 0.27).max(236.0);
    let hero_h = 192.0;
    let meter_area_w = area.w - lcd_w - gap;
    let card_w = (meter_area_w - gap * 2.0) / 3.0;

    let live = app.latest_live.as_ref();
    let u = live.map(|s| s.voltage_v as f32);
    let i = live.map(|s| s.current_a as f32);
    let p = live.map(|s| s.power_w as f32);
    let fl = live.map(|s| s.flags).unwrap_or(0);
    let vp_min = app.cfg.vp_min_mv as f32 / 1000.0;
    let vp_max = app.cfg.vp_max_mv as f32 / 1000.0;
    let vp = u
        .map(|uv| {
            if vp_max > vp_min {
                ((uv - vp_min) / (vp_max - vp_min) * 100.0).clamp(0.0, 100.0)
            } else {
                0.0
            }
        })
        .unwrap_or(0.0);

    // 3 Hero metric cards with smooth area sparklines
    let specs: [(&str, Option<f32>, &str, &str, Rgba, Rgba, Vec<f32>, String, String); 3] = [
        (
            "电压",
            u,
            "V",
            "{:.3}",
            t.u,
            t.u_soft,
            app.spark_u.iter().copied().collect(),
            if app.stats.has { format!("{:.2} ~ {:.2}", app.stats.v_min, app.stats.v_max) } else { "-- ~ --".into() },
            format!("电量 {:>3.0}%", vp),
        ),
        (
            "电流",
            i,
            "A",
            "{:.3}",
            t.i,
            t.i_soft,
            app.spark_i.iter().copied().collect(),
            if !app.connected {
                "--".into()
            } else if fl & flags::DEADBAND_NULL != 0 {
                "NULL".into()
            } else if fl & flags::REV_CURRENT != 0 {
                "REV".into()
            } else {
                "FWD".into()
            },
            format!("峰值 {:.3} A", app.stats.i_max),
        ),
        (
            "功率",
            p,
            "W",
            "{:.2}",
            t.p,
            t.p_soft,
            app.spark_p.iter().copied().collect(),
            format!("均值 {:.2} W", if app.stats.cnt > 0 { app.stats.p_sum / app.stats.cnt as f64 } else { 0.0 }),
            format!("峰值 {:.2} W", app.stats.p_max),
        ),
    ];

    for (idx, (label, val, unit, _, col, soft, spark, meta, foot)) in specs.iter().enumerate() {
        let cr = Rect::new(area.x + idx as f32 * (card_w + gap), area.y, card_w, hero_h);
        g.draw_card(cr, 11.0, t);
        // Accent top hairline gradient
        g.fill_round_gradient(
            Rect::new(cr.x + 1.0, cr.y + 0.5, cr.w * 0.72, 2.5),
            1.5,
            cr.x,
            cr.y,
            cr.x + cr.w * 0.72,
            cr.y,
            *col,
            col.with_a(0.0),
        );
        // Background sparkline
        if spark.len() >= 2 {
            let sr = Rect::new(cr.x + 2.0, cr.y + 78.0, cr.w - 4.0, cr.h - 82.0);
            draw_sparkline(g, sr, spark, *col);
        }
        // Header
        g.fill_circle(cr.x + 18.0, cr.y + 22.0, 5.5, *soft);
        g.fill_circle(cr.x + 18.0, cr.y + 22.0, 3.0, *col);
        g.text(label, Rect::new(cr.x + 29.0, cr.y + 12.0, 60.0, 20.0), 12.0, 2, false, 0, t.text_muted);
        g.text(meta, Rect::new(cr.x + 80.0, cr.y + 12.0, cr.w - 94.0, 20.0), 10.5, 1, true, 2, t.text_dim);

        // Hero value
        let v_str = match (idx, val) {
            (2, Some(x)) => format!("{x:.2}"),
            (_, Some(x)) => format!("{x:.3}"),
            _ => "--".into(),
        };
        let val_size = if card_w < 206.0 {
            24.0
        } else if card_w < 242.0 {
            28.0
        } else {
            34.0
        };
        g.text(
            &v_str,
            Rect::new(cr.x + 16.0, cr.y + 52.0, cr.w - 58.0, 48.0),
            val_size,
            3,
            true,
            0,
            if val.is_some() { t.text } else { t.text_dim.with_a(0.42) },
        );
        g.text(unit, Rect::new(cr.x + cr.w - 42.0, cr.y + 70.0, 26.0, 24.0), 13.5, 2, true, 2, t.text_dim);

        if idx == 0 {
            // Voltage percentage bar
            let bar = Rect::new(cr.x + 15.0, cr.y + hero_h - 26.0, cr.w - 72.0, 6.0);
            g.fill_round(bar, 3.0, t.bg_surface_2);
            if vp > 0.5 {
                let fw = (bar.w * vp / 100.0).max(6.0);
                g.fill_round_gradient(
                    Rect::new(bar.x, bar.y, fw, bar.h),
                    3.0,
                    bar.x,
                    bar.y,
                    bar.x + fw,
                    bar.y,
                    *col,
                    Rgba::hex(0xF59E0B, 1.0),
                );
            }
            g.text(&format!("{vp:.0}%"), Rect::new(bar.x + bar.w + 6.0, bar.y - 6.0, 42.0, 18.0), 10.5, 2, true, 2, *col);
        } else {
            g.text(foot, Rect::new(cr.x + 15.0, cr.y + hero_h - 30.0, cr.w - 30.0, 18.0), 11.0, 1, true, 0, t.text_dim);
        }
    }

    // Hardware LCD mirror card (exact 320x172 ST7789V aspect ratio & firmware ui_frme.c layout)
    let lr = Rect::new(area.x + meter_area_w + gap, area.y, lcd_w, hero_h);
    g.draw_card(lr, 11.0, t);
    g.text("屏幕镜像", Rect::new(lr.x + 12.0, lr.y + 6.0, 90.0, 16.0), 11.0, 2, false, 0, t.text_muted);
    let page_idx = live.map(|s| s.ui_page).unwrap_or(0).min(3);
    g.text(
        live.map(|s| s.ui_page_name.as_str()).unwrap_or("--"),
        Rect::new(lr.x + 100.0, lr.y + 6.0, lr.w - 112.0, 16.0),
        10.0,
        2,
        true,
        2,
        t.accent,
    );
    let bezel_pad = 4.0;
    let bezel_slot_top = lr.y + 25.0;
    let bezel_slot_h = hero_h - 25.0 - 30.0;
    let max_scr_w = (lr.w - 20.0 - bezel_pad * 2.0).max(80.0);
    let max_scr_h = (bezel_slot_h - bezel_pad * 2.0).max(43.0);
    let lcd_scale = (max_scr_w / 320.0).min(max_scr_h / 172.0);
    let scr_w = 320.0 * lcd_scale;
    let scr_h = 172.0 * lcd_scale;
    let bezel_w = scr_w + bezel_pad * 2.0;
    let bezel_h = scr_h + bezel_pad * 2.0;
    let bezel = Rect::new(
        lr.x + (lr.w - bezel_w) * 0.5,
        bezel_slot_top + (bezel_slot_h - bezel_h) * 0.5,
        bezel_w,
        bezel_h,
    );
    g.fill_round(bezel, 7.0, Rgba::hex(0x161A22, 1.0));
    g.stroke_round(bezel.inset(0.5), 7.0, Rgba(1.0, 1.0, 1.0, 0.08), 1.0);
    let scr = bezel.inset(bezel_pad);
    draw_lcd_mirror(app, g, scr, lcd_scale, page_idx);
    // Subtle glass sheen diagonal overlay
    g.fill_round_gradient(
        Rect::new(scr.x, scr.y, scr.w, scr.h * 0.45),
        2.0,
        scr.x,
        scr.y,
        scr.x + scr.w * 0.55,
        scr.y + scr.h * 0.45,
        Rgba(1.0, 1.0, 1.0, 0.05),
        Rgba(1.0, 1.0, 1.0, 0.0),
    );
    // Hardware key badges matching active firmware page (main.c:handle_key_event)
    let (k1_lbl, k2_lbl) = match page_idx {
        1 => ("KEY1 切页", "KEY2 保持"),
        2 => ("KEY1 切页", "KEY2 通道"),
        3 => ("KEY1 下一项", "KEY2 修改"),
        _ => ("KEY1 切页", "KEY2 子项"),
    };
    let kw = (lr.w - 30.0) * 0.5;
    for (k, (lbl, down)) in [
        (k1_lbl, live.is_some_and(|s| s.key1_down)),
        (k2_lbl, live.is_some_and(|s| s.key2_down)),
    ]
    .iter()
    .enumerate()
    {
        let kr = Rect::new(lr.x + 12.0 + k as f32 * (kw + 6.0), lr.y + hero_h - 27.0, kw, 19.0);
        g.fill_round(kr, 5.0, if *down { t.accent_soft } else { t.bg_surface_2 });
        g.stroke_round(kr.inset(0.5), 5.0, if *down { t.accent } else { t.border }, 1.0);
        g.text(lbl, kr, 10.0, 1, false, 1, if *down { t.accent } else { t.text_dim });
    }

    // Secondary telemetry strip (responsive stacked stats, zero overlap with flags)
    let strip = Rect::new(area.x, area.y + hero_h + gap, area.w, 46.0);
    g.draw_card(strip, 10.0, t);
    let r_load = live
        .filter(|s| s.current_a.abs() > 0.05)
        .map(|s| format!("{:.2} Ω", s.voltage_v / s.current_a.abs()))
        .unwrap_or_else(|| "--".into());
    let items = [
        ("容量 (Ah)", live.map(|s| format!("{:.3}", s.ah)).unwrap_or_else(|| "--".into())),
        ("电能 (Wh)", live.map(|s| format!("{:.3}", s.wh)).unwrap_or_else(|| "--".into())),
        ("温度", live.map(|s| format!("{:.1}°C", s.temp_c)).unwrap_or_else(|| "--".into())),
        ("等效负载", r_load),
        ("运行时间", live.map(|s| fmt_duration(s.uptime_s as f32)).unwrap_or_else(|| "--:--:--".into())),
        ("记录序号", live.map(|s| format!("#{}", s.log_seq)).unwrap_or_else(|| "--".into())),
    ];
    let (alarms, alarm_severe) = collect_firmware_alarms(app);
    let has_err_flag = (fl & (flags::ERR_INA226 | flags::ERR_LM75 | flags::ERR_FLASH) != 0)
        || live.is_some_and(|s| s.ui_state == 2);
    let flag_defs = [
        ("ERR", has_err_flag, t.err, t.err_bg),
        ("OV", fl & flags::OV != 0, t.warn, t.warn_bg),
        ("UV", fl & flags::UV != 0, t.warn, t.warn_bg),
        ("OC", fl & flags::OC != 0, t.warn, t.warn_bg),
        ("OP", fl & flags::OP != 0, t.warn, t.warn_bg),
        ("OT", fl & flags::OT != 0, t.warn, t.warn_bg),
        ("REV", fl & flags::REV_CURRENT != 0, t.accent, t.accent_soft),
        ("HLD", fl & flags::DISPLAY_HOLD != 0, t.accent, t.accent_soft),
        ("REC", fl & flags::LOG_ACTIVE != 0, t.ok, t.ok_bg),
    ];
    let flags_w = flag_defs.len() as f32 * 36.0 - 4.0;
    let flags_x = strip.x + strip.w - 14.0 - flags_w;
    let div_x = flags_x - 14.0;
    let items_w = (div_x - (strip.x + 14.0) - 10.0).max(200.0);
    let col_w = items_w / items.len() as f32;
    for (idx, (k, v)) in items.iter().enumerate() {
        let sx = strip.x + 14.0 + idx as f32 * col_w;
        if idx > 0 {
            g.draw_line(sx - 6.0, strip.y + 10.0, sx - 6.0, strip.y + strip.h - 10.0, t.border.with_a(0.65), 1.0);
        }
        g.text(k, Rect::new(sx, strip.y + 6.0, col_w - 10.0, 14.0), 9.5, 0, false, 0, t.text_dim);
        g.text(v, Rect::new(sx, strip.y + 21.0, col_w - 10.0, 19.0), 12.0, 2, true, 0, t.text);
    }
    g.draw_line(div_x, strip.y + 9.0, div_x, strip.y + strip.h - 9.0, t.border_strong, 1.0);
    let mut fx = flags_x;
    for (lbl, on, fg, bg) in flag_defs {
        let fr = Rect::new(fx, strip.y + 12.0, 32.0, 22.0);
        g.fill_round(fr, 5.5, if on { bg } else { t.bg_surface_2 });
        g.stroke_round(fr.inset(0.5), 5.5, if on { fg.with_a(0.45) } else { t.border }, 1.0);
        g.text(lbl, fr, 9.0, 3, true, 1, if on { fg } else { t.text_dim });
        fx += 36.0;
    }

    // Firmware alarm banner (shown only when any fault/warning is active)
    let mut sc_top = strip.y + strip.h + gap;
    if !alarms.is_empty() {
        let banner_h = 34.0;
        let br = Rect::new(area.x, sc_top, area.w, banner_h);
        let (fg, bg) = if alarm_severe { (t.err, t.err_bg) } else { (t.warn, t.warn_bg) };
        g.fill_round(br, 8.0, bg);
        g.stroke_round(br.inset(0.5), 8.0, fg.with_a(0.5), 1.0);
        let prefix = if alarm_severe { "固件故障" } else { "固件报警" };
        let msg = format!("{prefix}: {}", alarms.join(" · "));
        let ir = Rect::new(br.x + 11.0, br.y + (banner_h - 16.0) * 0.5, 16.0, 16.0);
        g.fill_round(ir, 8.0, fg.with_a(0.18));
        g.stroke_round(ir.inset(0.5), 8.0, fg.with_a(0.65), 1.0);
        g.text("!", ir, 10.5, 3, true, 1, fg);
        g.text(&msg, Rect::new(br.x + 34.0, br.y, br.w - 152.0, banner_h), 11.5, 2, false, 0, fg);
        g.text(
            &format!("flags=0x{fl:04X}"),
            Rect::new(br.x + br.w - 114.0, br.y, 102.0, banner_h),
            10.5,
            2,
            true,
            2,
            fg.with_a(0.9),
        );
        sc_top = br.y + br.h + gap;
    }

    // Oscilloscope card
    let sc_h = (area.y + area.h - sc_top).max(200.0);
    let sc = Rect::new(area.x, sc_top, area.w, sc_h);
    g.draw_card(sc, 11.0, t);

    // Toolbar
    let tb_y = sc.y + 10.0;
    let ch_meta = [("U", t.u, t.u_soft), ("I", t.i, t.i_soft), ("P", t.p, t.p_soft), ("T", t.t, t.err_bg)];
    let mut cx = sc.x + 12.0;
    for (ci, (lbl, col, soft)) in ch_meta.iter().enumerate() {
        let on = app.ch_on[ci];
        let br = Rect::new(cx, tb_y, 40.0, 28.0);
        g.fill_round(br, 6.5, if on { *soft } else { t.bg_surface_2 });
        g.stroke_round(br.inset(0.5), 6.5, if on { col.with_a(0.5) } else { t.border }, 1.0);
        g.fill_circle(br.x + 12.0, br.y + 14.0, 3.0, if on { *col } else { t.text_dim });
        g.text(lbl, Rect::new(br.x + 16.0, br.y, 18.0, br.h), 11.0, 3, true, 1, if on { *col } else { t.text_dim });
        push_hit(app, br, Action::ToggleCh(ci as u8), 200 + ci as u32);
        cx += 44.0;
    }
    g.draw_line(cx + 4.0, tb_y + 5.0, cx + 4.0, tb_y + 23.0, t.border_strong, 1.0);
    cx += 12.0;
    for (wi, win_n) in [100usize, 300, 600].iter().enumerate() {
        let br = Rect::new(cx, tb_y, 42.0, 28.0);
        let active = app.chart_window == *win_n;
        draw_button(app, g, t, br, &win_n.to_string(), Action::SetWindow(*win_n), 210 + wi as u32, if active { 4 } else { 0 }, true);
        cx += 46.0;
    }

    // Right oscilloscope buttons
    let mut rx = sc.x + sc.w - 12.0;
    for (label, act, key, style, en, bw) in [
        ("导出 CSV", Action::ExportLiveCsv, 224u32, 0u8, !app.live_points.is_empty(), 74.0),
        ("清空", Action::ClearLive, 223u32, 0u8, true, 48.0),
        (if app.chart_paused { "继续" } else { "暂停" }, Action::ToggleChartPause, 222u32, 0u8, true, 48.0),
        ("平滑", Action::ToggleSmooth, 221u32, if app.chart_smooth { 4 } else { 0 }, true, 48.0),
        ("清零统计", Action::EnergyReset, 220u32, 0u8, app.connected, 72.0),
        (if app.stream_on { "停推流" } else { "开推流" }, Action::ToggleStream, 219u32, 0u8, app.connected, 64.0),
    ] {
        rx -= bw;
        draw_button(app, g, t, Rect::new(rx, tb_y, bw, 28.0), label, act, key, style, en);
        rx -= 6.0;
    }

    let plot = Rect::new(sc.x + 12.0, sc.y + 48.0, sc.w - 24.0, sc.h - 80.0);
    app.scope_rect = plot;
    let start = app.live_points.len().saturating_sub(app.chart_window);
    let pts: Vec<ChartPt> = app.live_points.iter().skip(start).cloned().collect();
    draw_scope_plot(app, g, t, plot, &pts, app.ch_on, app.chart_smooth, app.y_min_s.value, app.y_max_s.value, "未连接设备", true);

    // Cursor bar
    let cb = Rect::new(sc.x + 14.0, sc.y + sc.h - 27.0, sc.w - 28.0, 22.0);
    let last = pts.last();
    let cb_txt = if let Some(pt) = last {
        format!(
            "N = {}   ·   t = {:.1}s   ·   U = {:.3} V   ·   I = {:.3} A   ·   P = {:.2} W   ·   T = {:.1} °C",
            app.live_points.len(), pt.t_s, pt.u, pt.i, pt.p, pt.t
        )
    } else {
        "N = 0   ·   连接设备后自动绘制实时波形".into()
    };
    g.text(&cb_txt, cb, 11.0, 0, true, 0, t.text_dim);
}

fn draw_sparkline(g: &mut Gfx, r: Rect, data: &[f32], col: Rgba) {
    if data.len() < 2 { return; }
    let mut lo = f32::INFINITY;
    let mut hi = f32::NEG_INFINITY;
    for &v in data { lo = lo.min(v); hi = hi.max(v); }
    let span = (hi - lo).max(0.5);
    let step = r.w / (data.len() - 1) as f32;
    let pts: Vec<(f32, f32)> = data
        .iter()
        .enumerate()
        .map(|(i, &v)| {
            let x = r.x + i as f32 * step;
            let norm = (v - lo) / span;
            let y = r.y + r.h - 6.0 - norm * (r.h - 14.0);
            (x, y)
        })
        .collect();
    g.draw_spline(
        &pts,
        col.with_a(0.65),
        1.6,
        Some((r.y + r.h, col.with_a(0.16), col.with_a(0.0))),
        true,
    );
}

fn draw_scope_plot(
    app: &App,
    g: &mut Gfx,
    t: &Theme,
    plot: Rect,
    pts: &[ChartPt],
    ch_on: [bool; 4],
    smooth: bool,
    y_min: f32,
    y_max: f32,
    empty_msg: &str,
    live_pulse: bool,
) {
    g.fill_round(plot, 8.0, t.bg_canvas);
    g.stroke_round(plot.inset(0.5), 8.0, t.border, 1.0);

    let pad_l = 48.0;
    let pad_r = 16.0;
    let pad_t = 14.0;
    let pad_b = 18.0;
    let inner = Rect::new(plot.x + pad_l, plot.y + pad_t, (plot.w - pad_l - pad_r).max(10.0), (plot.h - pad_t - pad_b).max(10.0));

    let span = (y_max - y_min).max(0.5);
    // Horizontal grid + axis labels
    for step in 0..=4 {
        let frac = step as f32 / 4.0;
        let yy = inner.y + inner.h * frac;
        g.draw_line(inner.x, yy, inner.x + inner.w, yy, t.grid, 1.0);
        let val = y_max - span * frac;
        g.text(&format!("{val:.1}"), Rect::new(plot.x + 4.0, yy - 8.0, pad_l - 10.0, 16.0), 10.0, 0, true, 2, t.text_dim);
    }

    if pts.len() < 2 {
        let ew = (empty_msg.chars().count() as f32 * 13.5 + 32.0).clamp(110.0, 320.0);
        let pill = Rect::new(inner.x + (inner.w - ew) * 0.5, inner.y + (inner.h - 32.0) * 0.5, ew, 32.0);
        g.fill_round(pill, 16.0, t.bg_canvas);
        g.stroke_round(pill.inset(0.5), 16.0, t.border, 1.0);
        g.text(empty_msg, pill, 12.0, 1, false, 1, t.text_dim);
        return;
    }

    g.push_clip(inner.inset(-2.0));
    let dx = inner.w / (pts.len() - 1).max(1) as f32;
    let series = [
        (0, t.u, 2.0f32),
        (1, t.i, 1.9f32),
        (2, t.p, 1.9f32),
        (3, t.t, 1.6f32),
    ];
    for (ci, col, sw) in series {
        if !ch_on[ci] { continue; }
        let coords: Vec<(f32, f32)> = pts
            .iter()
            .enumerate()
            .map(|(idx, pt)| {
                let v = match ci { 0 => pt.u, 1 => pt.i, 2 => pt.p, _ => pt.t };
                let x = inner.x + idx as f32 * dx;
                let norm = ((v - y_min) / span).clamp(-0.05, 1.05);
                let y = inner.y + inner.h * (1.0 - norm);
                (x, y)
            })
            .collect();
        g.draw_spline(
            &coords,
            col,
            sw,
            Some((inner.y + inner.h, col.with_a(0.14), col.with_a(0.0))),
            smooth,
        );
        if live_pulse {
            if let Some(&(lx, ly)) = coords.last() {
                let p = app.pulse_phase.sin() * 0.5 + 0.5;
                g.fill_circle(lx, ly, 4.5 + p * 4.5, col.with_a(0.18 + p * 0.14));
                g.fill_circle(lx, ly, 3.2, col);
            }
        }
    }
    g.pop_clip();

    // Hover crosshair + floating tooltip
    if inner.contains(app.cursor_x, app.cursor_y) {
        let rel = ((app.cursor_x - inner.x) / inner.w).clamp(0.0, 1.0);
        let idx = (rel * (pts.len() - 1) as f32).round() as usize;
        let pt = &pts[idx.min(pts.len() - 1)];
        let hx = inner.x + idx as f32 * dx;
        g.draw_line(hx, inner.y, hx, inner.y + inner.h, t.border_strong, 1.0);
        let tw = 148.0;
        let th = 96.0;
        let tx = if hx + tw + 14.0 > inner.x + inner.w { hx - tw - 12.0 } else { hx + 12.0 };
        let ty = (app.cursor_y - th * 0.5).clamp(inner.y + 4.0, inner.y + inner.h - th - 4.0);
        let tr = Rect::new(tx, ty, tw, th);
        g.fill_round(tr, 8.0, t.bg_surface.with_a(0.95));
        g.stroke_round(tr.inset(0.5), 8.0, t.border_strong, 1.0);
        g.text(&format!("t = {:.1} s", pt.t_s), Rect::new(tr.x + 10.0, tr.y + 6.0, tw - 20.0, 16.0), 10.5, 2, true, 0, t.text_muted);
        let lines = [
            (format!("U  {:.3} V", pt.u), t.u),
            (format!("I  {:.3} A", pt.i), t.i),
            (format!("P  {:.2} W", pt.p), t.p),
            (format!("T  {:.1} °C", pt.t), t.t),
        ];
        for (k, (s, c)) in lines.iter().enumerate() {
            g.text(s, Rect::new(tr.x + 10.0, tr.y + 24.0 + k as f32 * 16.5, tw - 20.0, 16.0), 11.0, 2, true, 0, *c);
        }
    }
}

fn draw_logs(app: &mut App, g: &mut Gfx, t: &Theme, area: Rect) {
    let gap = 12.0;
    let bar = Rect::new(area.x, area.y, area.w, 50.0);
    g.draw_card(bar, 10.0, t);
    let mut x = bar.x + 12.0;
    draw_button(app, g, t, Rect::new(x, bar.y + 10.0, 74.0, 30.0), "读取信息", Action::LogInfo, 300, 0, app.connected);
    x += 84.0;
    g.text("起始", Rect::new(x, bar.y, 32.0, bar.h), 11.5, 0, false, 0, t.text_muted);
    draw_field(app, g, t, Rect::new(x + 32.0, bar.y + 10.0, 72.0, 30.0), FieldId::LogStart, "0", true, 2, 301);
    x += 112.0;
    g.text("条数", Rect::new(x, bar.y, 32.0, bar.h), 11.5, 0, false, 0, t.text_muted);
    draw_field(app, g, t, Rect::new(x + 32.0, bar.y + 10.0, 72.0, 30.0), FieldId::LogLimit, "300", true, 2, 302);
    x += 114.0;
    draw_button(app, g, t, Rect::new(x, bar.y + 10.0, 78.0, 30.0), "下载记录", Action::LogDownload, 303, 1, app.connected);

    let mut rx = bar.x + bar.w - 12.0;
    rx -= 76.0;
    draw_button(app, g, t, Rect::new(rx, bar.y + 10.0, 76.0, 30.0), "清空记录", Action::LogClearOpen, 306, 2, app.connected);
    rx -= 78.0;
    draw_button(app, g, t, Rect::new(rx, bar.y + 10.0, 72.0, 30.0), "导出 JSON", Action::LogExportJson, 305, 0, !app.hist_records.is_empty());
    rx -= 74.0;
    draw_button(app, g, t, Rect::new(rx, bar.y + 10.0, 68.0, 30.0), "导出 CSV", Action::LogExportCsv, 304, 0, !app.hist_records.is_empty());

    let status_x = x + 90.0;
    let status_w = (rx - 14.0 - status_x).max(0.0);
    if status_w >= 80.0 {
        if let Some(info) = &app.log_info {
            let info_txt = format!("总量 {} / {}  ({:.1}%)", info.count, info.capacity, info.count as f32 / info.capacity.max(1) as f32 * 100.0);
            g.text(&info_txt, Rect::new(status_x, bar.y, status_w, bar.h), 11.0, 1, true, 0, t.text_muted);
        } else if !app.log_status.is_empty() {
            g.text(&app.log_status, Rect::new(status_x, bar.y, status_w, bar.h), 11.0, 1, false, 0, t.text_muted);
        }
    }

    // History chart
    let hc_h = (area.h * 0.38).clamp(210.0, 300.0);
    let hc = Rect::new(area.x, bar.y + bar.h + gap, area.w, hc_h);
    g.draw_card(hc, 11.0, t);
    g.text("历史波形", Rect::new(hc.x + 14.0, hc.y + 9.0, 120.0, 20.0), 12.0, 2, false, 0, t.text);
    let hint_txt = if app.hist_zoom > 1.01 {
        format!("缩放 {:.1}x  ·  滚轮缩放 / 拖拽平移", app.hist_zoom)
    } else {
        "滚轮缩放 / 拖拽平移".into()
    };
    g.text(&hint_txt, Rect::new(hc.x + 140.0, hc.y + 9.0, hc.w - 154.0, 20.0), 10.5, 0, false, 2, t.text_dim);
    let plot = Rect::new(hc.x + 12.0, hc.y + 34.0, hc.w - 24.0, hc.h - 46.0);
    app.hist_rect = plot;
    let total = app.hist_records.len();
    let vis_n = ((total as f32 / app.hist_zoom.max(1.0)).round() as usize).clamp(2.min(total), total.max(2));
    let start = (app.hist_pan as usize).min(total.saturating_sub(vis_n));
    let pts: Vec<ChartPt> = app
        .hist_records
        .iter()
        .skip(start)
        .take(vis_n)
        .map(|r| ChartPt { t_s: r.uptime_s as f32, u: r.voltage_v as f32, i: r.current_a as f32, p: r.power_w as f32, t: r.temp_c as f32 })
        .collect();
    let (mut lo, mut hi) = (0.0f32, 30.0f32);
    if !pts.is_empty() {
        lo = pts.iter().map(|p| p.u.min(p.i).min(p.p)).fold(f32::INFINITY, f32::min).max(0.0);
        hi = pts.iter().map(|p| p.u.max(p.i).max(p.p)).fold(1.0f32, f32::max) * 1.12;
    }
    draw_scope_plot(app, g, t, plot, &pts, [true, true, true, false], app.chart_smooth, lo, hi, "尚未读取历史记录（滚轮缩放 / 拖拽平移）", false);

    // Table card
    let tc_y = hc.y + hc.h + gap;
    let tc = Rect::new(area.x, tc_y, area.w, (area.y + area.h - tc_y).max(160.0));
    g.draw_card(tc, 11.0, t);
    g.text("数据明细", Rect::new(tc.x + 14.0, tc.y + 10.0, 100.0, 24.0), 12.0, 2, false, 0, t.text);
    draw_field(app, g, t, Rect::new(tc.x + tc.w - 220.0, tc.y + 8.0, 206.0, 26.0), FieldId::LogSearch, "搜索序号 / 数值...", false, 0, 307);

    let q = app.field(FieldId::LogSearch).trim().to_lowercase();
    let filtered: Vec<&crate::protocol::LogRecord> = if q.is_empty() {
        app.hist_records.iter().collect()
    } else {
        app.hist_records
            .iter()
            .filter(|r| format!("{} {:.3} {:.3}", r.seq, r.voltage_v, r.current_a).contains(&q))
            .collect()
    };

    let head = Rect::new(tc.x + 12.0, tc.y + 40.0, tc.w - 24.0, 26.0);
    g.fill_round(head, 6.0, t.bg_surface_2);
    let cols = ["序号", "时间 (s)", "电压 (V)", "电流 (A)", "功率 (W)", "温度 (°C)"];
    let cw = head.w / 6.0;
    for (ci, c_lbl) in cols.iter().enumerate() {
        g.text(c_lbl, Rect::new(head.x + ci as f32 * cw + 8.0, head.y, cw - 16.0, head.h), 11.0, 2, false, if ci == 0 { 0 } else { 2 }, t.text_muted);
    }

    let body = Rect::new(tc.x + 12.0, head.y + head.h + 4.0, tc.w - 24.0, (tc.h - 78.0).max(40.0));
    g.push_clip(body);
    let row_h = 26.0;
    let max_scroll = (filtered.len() as f32 * row_h - body.h).max(0.0);
    app.log_scroll = app.log_scroll.clamp(0.0, max_scroll);
    let first = (app.log_scroll / row_h).floor() as usize;
    let count = (body.h / row_h).ceil() as usize + 2;
    for (i, rec) in filtered.iter().enumerate().skip(first).take(count) {
        let yy = body.y + i as f32 * row_h - app.log_scroll;
        if i % 2 == 1 {
            g.fill_rect(Rect::new(body.x, yy, body.w, row_h), t.bg_surface_2.with_a(0.38));
        }
        g.draw_line(body.x, yy + row_h - 0.5, body.x + body.w, yy + row_h - 0.5, t.border.with_a(0.45), 1.0);
        let vals = [
            rec.seq.to_string(),
            format!("{:.1}", rec.uptime_s),
            format!("{:.3}", rec.voltage_v),
            format!("{:.3}", rec.current_a),
            format!("{:.2}", rec.power_w),
            format!("{:.1}", rec.temp_c),
        ];
        for (ci, v) in vals.iter().enumerate() {
            g.text(v, Rect::new(body.x + ci as f32 * cw + 8.0, yy, cw - 16.0, row_h), 11.0, 0, true, if ci == 0 { 0 } else { 2 }, t.text);
        }
    }
    if filtered.is_empty() {
        g.text("无匹配记录", body, 12.0, 0, false, 1, t.text_dim);
    }
    g.pop_clip();
}

fn draw_config(app: &mut App, g: &mut Gfx, t: &Theme, area: Rect) {
    let gap = 10.0;
    let can_save = app.can_save_cfg();
    let can_edit = app.can_edit_cfg();
    let top_bar = Rect::new(area.x, area.y, area.w, 46.0);
    g.draw_card(top_bar, 10.0, t);
    g.text(
        &format!("SEQ {} {}", app.cfg.seq, if app.cfg_dirty { "· 未保存" } else { "" }),
        Rect::new(top_bar.x + 14.0, top_bar.y, 160.0, top_bar.h),
        12.0,
        2,
        true,
        0,
        if app.cfg_dirty { t.warn } else { t.text_muted },
    );
    let rx = top_bar.x + top_bar.w - 12.0;
    let status_max = (rx - 264.0 - (top_bar.x + 180.0)).max(0.0);
    if app.connected && !can_save && status_max >= 60.0 {
        let msg = app.cfg_version_status_label();
        g.text(&msg, Rect::new(top_bar.x + 180.0, top_bar.y, status_max, top_bar.h), 11.5, 2, false, 0, t.err);
    } else if !app.cfg_status.0.is_empty() && status_max >= 60.0 {
        let sc = match app.cfg_status.1 { 1 => t.ok, 2 => t.err, _ => t.text_muted };
        g.text(&app.cfg_status.0, Rect::new(top_bar.x + 180.0, top_bar.y, status_max, top_bar.h), 11.5, 1, false, 0, sc);
    }
    draw_button(app, g, t, Rect::new(rx - 82.0, top_bar.y + 8.0, 82.0, 30.0), "保存配置", Action::CfgSave, 402, 1, can_save);
    draw_button(app, g, t, Rect::new(rx - 166.0, top_bar.y + 8.0, 76.0, 30.0), "恢复默认", Action::CfgDefaults, 401, 0, can_edit);
    draw_button(app, g, t, Rect::new(rx - 250.0, top_bar.y + 8.0, 76.0, 30.0), "读取配置", Action::CfgRead, 400, 0, app.connected);

    let cy = top_bar.y + top_bar.h + gap;
    let cw = (area.w - gap * 2.0) / 3.0;
    let ch = 304.0;
    let field_w = (cw * 0.42).clamp(96.0, 128.0);
    let label_w = (cw - field_w - 40.0).max(80.0);

    // Card 1: Calibration
    let c1 = Rect::new(area.x, cy, cw, ch);
    g.draw_card(c1, 11.0, t);
    g.text("采样校准", Rect::new(c1.x + 16.0, c1.y + 9.0, cw - 32.0, 22.0), 13.0, 2, false, 0, t.text);
    g.draw_line(c1.x + 16.0, c1.y + 36.0, c1.x + cw - 16.0, c1.y + 36.0, t.border.with_a(0.75), 1.0);
    let cal_rows = [
        ("分流电阻 (μΩ)", FieldId::CfgShunt, 410u32),
        ("电压增益 (ppm)", FieldId::CfgVg, 411),
        ("电压偏置 (mV)", FieldId::CfgVo, 412),
        ("电流增益 (ppm)", FieldId::CfgIg, 413),
        ("电流偏置 (mA)", FieldId::CfgIo, 414),
    ];
    for (i, (lbl, fid, key)) in cal_rows.iter().enumerate() {
        let yy = c1.y + 52.0 + i as f32 * 44.0;
        g.text(lbl, Rect::new(c1.x + 16.0, yy, label_w, 30.0), 12.0, 0, false, 0, t.text_muted);
        draw_field(app, g, t, Rect::new(c1.x + cw - field_w - 16.0, yy, field_w, 30.0), *fid, "0", true, 2, *key);
    }

    // Card 2: Protection (7 rows including UVP & OPP)
    let c2 = Rect::new(area.x + cw + gap, cy, cw, ch);
    g.draw_card(c2, 11.0, t);
    g.text("保护阈值", Rect::new(c2.x + 16.0, c2.y + 9.0, cw - 110.0, 22.0), 13.0, 2, false, 0, t.text);
    g.text("0 = 关闭", Rect::new(c2.x + cw - 90.0, c2.y + 10.0, 74.0, 20.0), 10.5, 0, false, 2, t.text_dim);
    g.draw_line(c2.x + 16.0, c2.y + 36.0, c2.x + cw - 16.0, c2.y + 36.0, t.border.with_a(0.75), 1.0);
    let pro_rows = [
        ("过压保护 (V)", FieldId::CfgOvp, 415u32),
        ("欠压报警 (V)", FieldId::CfgUvp, 420),
        ("过流保护 (A)", FieldId::CfgOcp, 416),
        ("过功率保护 (W)", FieldId::CfgOpp, 421),
        ("过温保护 (°C)", FieldId::CfgOtp, 417),
        ("电量下限 (V)", FieldId::CfgVpMin, 418),
        ("电量上限 (V)", FieldId::CfgVpMax, 419),
    ];
    for (i, (lbl, fid, key)) in pro_rows.iter().enumerate() {
        let yy = c2.y + 46.0 + i as f32 * 35.5;
        g.text(lbl, Rect::new(c2.x + 16.0, yy, label_w, 28.0), 12.0, 0, false, 0, t.text_muted);
        draw_field(app, g, t, Rect::new(c2.x + cw - field_w - 16.0, yy, field_w, 28.0), *fid, "0", true, 2, *key);
    }

    // Card 3: Display & switches
    let c3 = Rect::new(area.x + (cw + gap) * 2.0, cy, cw, ch);
    g.draw_card(c3, 11.0, t);
    g.text("显示设置", Rect::new(c3.x + 16.0, c3.y + 9.0, cw - 32.0, 22.0), 13.0, 2, false, 0, t.text);
    g.draw_line(c3.x + 16.0, c3.y + 36.0, c3.x + cw - 16.0, c3.y + 36.0, t.border.with_a(0.75), 1.0);
    g.text("背光亮度", Rect::new(c3.x + 16.0, c3.y + 50.0, 80.0, 24.0), 12.0, 0, false, 0, t.text_muted);
    g.text(&format!("{}%", app.cfg.backlight_pct), Rect::new(c3.x + cw - 70.0, c3.y + 50.0, 54.0, 24.0), 12.0, 2, true, 2, t.accent);
    let track = Rect::new(c3.x + 24.0, c3.y + 82.0, cw - 48.0, 6.0);
    app.bl_slider_rect = Rect::new(track.x - 8.0, track.y - 10.0, track.w + 16.0, 26.0);
    g.fill_round(track, 3.0, t.bg_surface_2);
    let pct = (app.cfg.backlight_pct as f32 / 100.0).clamp(0.0, 1.0);
    g.fill_round(Rect::new(track.x, track.y, (track.w * pct).max(6.0), 6.0), 3.0, t.accent);
    let tx = track.x + track.w * pct;
    g.fill_circle(tx, track.y + 4.2, 9.0, Rgba(0.0, 0.0, 0.0, 0.22));
    g.fill_circle(tx, track.y + 3.0, 8.0, Rgba::hex(0xFFFFFF, 1.0));
    g.stroke_circle(tx, track.y + 3.0, 8.0, t.accent, 2.0);
    g.draw_line(c3.x + 16.0, c3.y + 108.0, c3.x + cw - 16.0, c3.y + 108.0, t.border.with_a(0.6), 1.0);

    let toggles = [
        ("屏幕旋转 180°", app.tgl_rot.value, Action::CfgToggleRot, 430u32),
        ("反色显示", app.tgl_inv.value, Action::CfgToggleInv, 431),
        ("BGR 像素排列", app.tgl_bgr.value, Action::CfgToggleBgr, 432),
    ];
    for (i, (lbl, pos, act, key)) in toggles.iter().enumerate() {
        let yy = c3.y + 144.0 + i as f32 * 50.0;
        g.text(lbl, Rect::new(c3.x + 16.0, yy - 12.0, cw - 82.0, 24.0), 12.0, 0, false, 0, t.text_muted);
        draw_toggle_en(app, g, t, c3.x + cw - 54.0, yy, *pos, *act, *key, can_edit);
    }

    // Row 2: Buzzer Alarm & Sound Effects (full width)
    let bz_y = cy + ch + gap;
    let bz_h = 186.0;
    let cbz = Rect::new(area.x, bz_y, area.w, bz_h);
    let buz_en = (app.cfg.buzzer_flags & crate::protocol::buzzer_flags::DIS_ALL) == 0;
    let buz_sub_col = if buz_en { t.text_muted } else { t.text_dim };
    g.draw_card(cbz, 11.0, t);
    g.text("蜂鸣器报警", Rect::new(cbz.x + 16.0, cbz.y + 8.0, 120.0, 22.0), 13.0, 2, false, 0, t.text);
    g.text("无源蜂鸣器 · DET402 (2731 Hz) · PB10", Rect::new(cbz.x + 104.0, cbz.y + 10.0, 280.0, 19.0), 10.5, 0, false, 0, t.text_dim);
    draw_button(
        app,
        g,
        t,
        Rect::new(cbz.x + cbz.w - 150.0, cbz.y + 7.0, 82.0, 25.0),
        "试听音效",
        Action::BuzzerTest,
        470,
        4,
        app.connected,
    );
    draw_toggle_en(app, g, t, cbz.x + cbz.w - 54.0, cbz.y + 19.5, app.tgl_buz.value, Action::CfgToggleBuzzerMaster, 471, can_edit);
    g.draw_line(cbz.x + 16.0, cbz.y + 38.0, cbz.x + cbz.w - 16.0, cbz.y + 38.0, t.border.with_a(0.75), 1.0);

    let bz_split_x = cbz.x + (cbz.w * 0.42).round();
    g.draw_line(bz_split_x, cbz.y + 48.0, bz_split_x, cbz.y + bz_h - 12.0, t.border.with_a(0.6), 1.0);

    // Left: Alarm trigger source enables (3x2 grid)
    let left_inner_w = bz_split_x - cbz.x - 32.0;
    g.text("报警触发源", Rect::new(cbz.x + 16.0, cbz.y + 47.0, left_inner_w, 20.0), 11.5, 2, false, 0, buz_sub_col);
    use crate::protocol::buzzer_flags as bf;
    let src_items = [
        ("过压 OV", app.tgl_buz_ov.value, bf::DIS_OV, 472u32),
        ("欠压 UV", app.tgl_buz_uv.value, bf::DIS_UV, 473),
        ("过流 OC", app.tgl_buz_oc.value, bf::DIS_OC, 474),
        ("过功率 OP", app.tgl_buz_op.value, bf::DIS_OP, 475),
        ("过温 OT", app.tgl_buz_ot.value, bf::DIS_OT, 476),
        ("故障 ERR", app.tgl_buz_err.value, bf::DIS_ERR, 477),
    ];
    let sg_gap = 12.0;
    let sg_w = (left_inner_w - sg_gap * 2.0) / 3.0;
    for (i, (lbl, pos, bit, key)) in src_items.iter().enumerate() {
        let col = (i % 3) as f32;
        let row = (i / 3) as f32;
        let sx = cbz.x + 16.0 + col * (sg_w + sg_gap);
        let sy = cbz.y + 92.0 + row * 46.0;
        g.text(lbl, Rect::new(sx, sy - 11.0, (sg_w - 42.0).max(36.0), 22.0), 11.5, 0, false, 0, buz_sub_col);
        draw_toggle_en(app, g, t, sx + sg_w - 38.0, sy, *pos, Action::CfgToggleBuzzerFlag(*bit), *key, can_edit && buz_en);
    }

    // Right: Sound effect presets (7 items) + Volume (3 items)
    let rx0 = bz_split_x + 18.0;
    let rw_inner = cbz.x + cbz.w - 16.0 - rx0;
    g.text("报警音效", Rect::new(rx0, cbz.y + 47.0, 100.0, 20.0), 11.5, 2, false, 0, buz_sub_col);
    let snd_gap = 8.0;
    let snd_bw = ((rw_inner - snd_gap * 3.0) / 4.0).clamp(66.0, 128.0);
    for (i, lbl) in crate::protocol::buzzer_sound::NAMES.iter().enumerate() {
        let col = (i % 4) as f32;
        let row = (i / 4) as f32;
        let bx = rx0 + col * (snd_bw + snd_gap);
        let by = cbz.y + 72.0 + row * 34.0;
        let active = app.cfg.buzzer_sound == i as u8;
        draw_button(
            app,
            g,
            t,
            Rect::new(bx, by, snd_bw, 28.0),
            lbl,
            Action::CfgSetBuzzerSound(i as u8),
            480 + i as u32,
            if active { 4 } else { 0 },
            can_edit,
        );
    }

    let vol_y = cbz.y + bz_h - 38.0;
    g.text("报警音量", Rect::new(rx0, vol_y, 70.0, 26.0), 11.5, 2, false, 0, buz_sub_col);
    let v_bw = 68.0;
    let mut vx = rx0 + 72.0;
    for (i, (lbl, mode)) in [
        ("轻柔", crate::protocol::buzzer_volume::LOW),
        ("标准", crate::protocol::buzzer_volume::NORMAL),
        ("洪亮", crate::protocol::buzzer_volume::HIGH),
    ]
    .iter()
    .enumerate()
    {
        let active = app.cfg.buzzer_volume == *mode;
        draw_button(
            app,
            g,
            t,
            Rect::new(vx, vol_y, v_bw, 26.0),
            lbl,
            Action::CfgSetBuzzerVolume(*mode),
            490 + i as u32,
            if active { 4 } else { 0 },
            can_edit,
        );
        vx += v_bw + 8.0;
    }

    // Row 3: Ported Astra Boot & UI Animation Settings
    let r2_y = bz_y + bz_h + gap;
    let r2_h = (area.y + area.h - r2_y).clamp(182.0, 224.0);
    let left_w = ((area.w - gap) * 0.36).round();
    let right_w = area.w - gap - left_w;

    // Card 4: Boot animation settings (enable + delay duration only)
    let cb = Rect::new(area.x, r2_y, left_w, r2_h);
    let boot_en = app.cfg.boot_anim_disable == 0;
    let boot_sub_col = if boot_en { t.text_muted } else { t.text_dim };
    g.draw_card(cb, 11.0, t);
    g.text("开机动画", Rect::new(cb.x + 16.0, cb.y + 9.0, cb.w - 110.0, 22.0), 13.0, 2, false, 0, t.text);
    draw_toggle_en(app, g, t, cb.x + cb.w - 54.0, cb.y + 20.0, app.tgl_boot.value, Action::CfgToggleBootAnim, 433, can_edit);
    g.draw_line(cb.x + 16.0, cb.y + 36.0, cb.x + cb.w - 16.0, cb.y + 36.0, t.border.with_a(0.75), 1.0);

    let bh_y = cb.y + 52.0;
    g.text("延迟时间", Rect::new(cb.x + 16.0, bh_y, 76.0, 28.0), 12.0, 0, false, 0, boot_sub_col);
    let seg_bw = 56.0;
    let mut sx = cb.x + cb.w - 16.0 - (seg_bw * 3.0 + 12.0);
    for (idx, (lbl, mode)) in [
        ("短", crate::protocol::boot_anim_hold::SHORT),
        ("标准", crate::protocol::boot_anim_hold::NORMAL),
        ("长", crate::protocol::boot_anim_hold::LONG),
    ]
    .iter()
    .enumerate()
    {
        let active = app.cfg.boot_anim_hold == *mode;
        draw_button(
            app,
            g,
            t,
            Rect::new(sx, bh_y, seg_bw, 28.0),
            lbl,
            Action::CfgSetBootHold(*mode),
            445 + idx as u32,
            if active { 4 } else { 0 },
            can_edit && boot_en,
        );
        sx += seg_bw + 6.0;
    }

    let hint_text = if boot_en {
        "开机时播放默认启动动画，可按任意键跳过。"
    } else {
        "已关闭开机动画，上电后直接进入主界面。"
    };
    g.text(hint_text, Rect::new(cb.x + 16.0, bh_y + 40.0, cb.w - 32.0, 24.0), 11.5, 0, false, 0, t.text_dim);

    // Card 5: UI Astra transition animations
    let cu = Rect::new(area.x + left_w + gap, r2_y, right_w, r2_h);
    let ui_en = (app.cfg.ui_anim_flags & crate::protocol::ui_anim_flags::DIS_ALL) == 0;
    g.draw_card(cu, 11.0, t);
    g.text("界面过渡动画 (Astra)", Rect::new(cu.x + 16.0, cu.y + 9.0, cu.w - 110.0, 22.0), 13.0, 2, false, 0, t.text);
    draw_toggle_en(app, g, t, cu.x + cu.w - 54.0, cu.y + 20.0, app.tgl_ui_anim.value, Action::CfgToggleUiAnimMaster, 450, can_edit);
    g.draw_line(cu.x + 16.0, cu.y + 36.0, cu.x + cu.w - 16.0, cu.y + 36.0, t.border.with_a(0.75), 1.0);

    let ui_items = [
        ("切页百叶擦除 (Wipe)", app.tgl_ui_wipe.value, Action::CfgToggleUiWipe, 451u32),
        ("弹性页码指示 (Pips)", app.tgl_ui_pips.value, Action::CfgToggleUiPips, 452),
        ("分隔线展开 (Chrome)", app.tgl_ui_chrome.value, Action::CfgToggleUiChrome, 453),
        ("平滑进度条 (Bars)", app.tgl_ui_bars.value, Action::CfgToggleUiBars, 454),
        ("副信息滑入 (Slide)", app.tgl_ui_slide.value, Action::CfgToggleUiSlide, 455),
        ("菜单滑动高亮 (List)", app.tgl_ui_list.value, Action::CfgToggleUiList, 456),
        ("悬浮提示条 (Toast)", app.tgl_ui_toast.value, Action::CfgToggleUiToast, 457),
    ];
    let col_gap = 20.0;
    let col_w = (cu.w - 32.0 - col_gap) * 0.5;
    let ui_step = ((r2_h - 86.0) / 4.0).clamp(24.0, 32.0);
    let ui_sub_col = if ui_en { t.text_muted } else { t.text_dim };
    for (i, (lbl, pos, act, key)) in ui_items.iter().enumerate() {
        let col = (i % 2) as f32;
        let row = (i / 2) as f32;
        let x0 = cu.x + 16.0 + col * (col_w + col_gap);
        let yy = cu.y + 52.0 + row * ui_step;
        g.text(lbl, Rect::new(x0, yy - 11.0, col_w - 50.0, 22.0), 11.5, 0, false, 0, ui_sub_col);
        draw_toggle_en(app, g, t, x0 + col_w - 38.0, yy, *pos, *act, *key, can_edit && ui_en);
    }

    let sp_y = cu.y + cu.h - 38.0;
    g.draw_line(cu.x + 16.0, sp_y - 6.0, cu.x + cu.w - 16.0, sp_y - 6.0, t.border.with_a(0.55), 1.0);
    g.text("全局缓动速度", Rect::new(cu.x + 16.0, sp_y, 120.0, 26.0), 11.5, 0, false, 0, ui_sub_col);
    let sp_bw = 62.0;
    let mut ux = cu.x + cu.w - 16.0 - (sp_bw * 3.0 + 12.0);
    for (idx, (lbl, mode)) in [
        ("慢", crate::protocol::anim_speed::SLOW),
        ("标准", crate::protocol::anim_speed::NORMAL),
        ("快", crate::protocol::anim_speed::FAST),
    ]
    .iter()
    .enumerate()
    {
        let active = app.cfg.anim_speed == *mode;
        draw_button(
            app,
            g,
            t,
            Rect::new(ux, sp_y, sp_bw, 26.0),
            lbl,
            Action::CfgSetAnimSpeed(*mode),
            460 + idx as u32,
            if active { 4 } else { 0 },
            can_edit,
        );
        ux += sp_bw + 6.0;
    }
}

fn draw_ota(app: &mut App, g: &mut Gfx, t: &Theme, area: Rect) {
    let seg_w = 240.0;
    let seg = Rect::new(area.x, area.y, seg_w, 34.0);
    g.fill_round(seg, 9.0, t.bg_surface);
    g.stroke_round(seg.inset(0.5), 9.0, t.border, 1.0);
    let pill = Rect::new(seg.x + 3.0 + app.ota_seg.value * (seg_w * 0.5 - 3.0), seg.y + 3.0, seg_w * 0.5 - 3.0, 28.0);
    g.fill_round(pill, 7.0, t.accent_soft);
    for (pi, lbl) in ["设备固件", "上位机"].iter().enumerate() {
        let pr = Rect::new(seg.x + pi as f32 * seg_w * 0.5, seg.y, seg_w * 0.5, seg.h);
        g.text(lbl, pr, 12.0, if app.ota_pane == pi as u8 { 2 } else { 1 }, false, 1, if app.ota_pane == pi as u8 { t.accent } else { t.text_muted });
        push_hit(app, pr, Action::OtaPane(pi as u8), 500 + pi as u32);
    }

    let cy = seg.y + seg.h + 12.0;
    let ch = area.y + area.h - cy;
    if app.ota_pane == 0 {
        // Remote firmware card
        let has_fw_notes = !app.fw_notes_cache.is_empty();
        let c1_h = if has_fw_notes { 226.0 } else { 88.0 };
        let c1 = Rect::new(area.x, cy, area.w, c1_h);
        g.draw_card(c1, 11.0, t);
        g.text("在线固件", Rect::new(c1.x + 16.0, c1.y + 12.0, 120.0, 22.0), 13.0, 2, false, 0, t.text);
        let mut bx = c1.x + c1.w - 16.0;
        bx -= 86.0;
        draw_button(app, g, t, Rect::new(bx, c1.y + 28.0, 86.0, 30.0), "检查更新", Action::FwCheck, 510, 0, true);
        if let Some(fc) = &app.fw_check {
            if fc.update_available && fc.can_ota {
                bx -= 94.0;
                draw_button(app, g, t, Rect::new(bx, c1.y + 28.0, 86.0, 30.0), "下载校验", Action::FwDownload, 511, 1, app.fw_dl_pct.is_none());
            }
            bx -= 86.0;
            draw_button(app, g, t, Rect::new(bx, c1.y + 28.0, 78.0, 30.0), "更新说明", Action::FwNotes, 512, 0, true);
        }
        let status_w = (bx - (c1.x + 16.0) - 14.0).max(120.0);
        g.text(&app.fw_status, Rect::new(c1.x + 16.0, c1.y + 42.0, status_w, 24.0), 11.5, 0, false, 0, t.text_muted);
        if !app.fw_notes_cache.is_empty() {
            let nr = Rect::new(c1.x + 16.0, c1.y + 78.0, c1.w - 32.0, 132.0);
            app.fw_notes_rect = nr;
            g.fill_round(nr, 8.0, t.bg_log);
            g.stroke_round(nr.inset(0.5), 8.0, t.border, 1.0);
            let total_h = crate::richtext::render_rich_blocks(g, t, nr, &app.fw_notes_cache, app.fw_notes_scroll);
            app.fw_notes_content_h = total_h;
            let max_s = (total_h - nr.h).max(0.0);
            if app.fw_notes_scroll > max_s {
                app.fw_notes_scroll = max_s;
            }
        } else {
            app.fw_notes_rect = Rect::default();
            app.fw_notes_content_h = 0.0;
        }

        // Local firmware drop & flash card
        let c2 = Rect::new(area.x, c1.y + c1.h + 12.0, area.w, (ch - c1_h - 12.0).max(220.0));
        g.draw_card(c2, 11.0, t);
        let drop = Rect::new(c2.x + 16.0, c2.y + 16.0, c2.w - 32.0, 82.0);
        g.fill_round(drop, 9.0, t.bg_surface_2);
        g.stroke_round(drop.inset(0.5), 9.0, if app.ota_file.is_some() { t.accent.with_a(0.55) } else { t.border_strong }, 1.2);
        if let Some(meta) = &app.ota_file {
            let name = meta.file_path.split(['\\', '/']).last().unwrap_or(&meta.file_path);
            g.text(name, Rect::new(drop.x + 16.0, drop.y + 14.0, drop.w - 150.0, 22.0), 13.0, 2, true, 0, t.text);
            g.text(
                &format!("{}  ·  CRC32 {}  ·  {} 分片", fmt_bytes(meta.size), meta.crc32_hex, meta.chunks),
                Rect::new(drop.x + 16.0, drop.y + 42.0, drop.w - 150.0, 20.0),
                11.0,
                0,
                true,
                0,
                if meta.valid_size { t.text_muted } else { t.err },
            );
        } else {
            g.text("将 .bin 固件文件拖入窗口，或点击右侧选择", Rect::new(drop.x + 16.0, drop.y, drop.w - 150.0, drop.h), 12.5, 1, false, 0, t.text_muted);
        }
        draw_button(app, g, t, Rect::new(drop.x + drop.w - 104.0, drop.y + 26.0, 88.0, 30.0), "选择文件", Action::OtaPick, 513, 0, true);

        // Version + action + pipeline
        g.text("目标版本", Rect::new(c2.x + 16.0, c2.y + 114.0, 62.0, 30.0), 12.0, 0, false, 0, t.text_muted);
        draw_field(app, g, t, Rect::new(c2.x + 78.0, c2.y + 114.0, 120.0, 30.0), FieldId::OtaVersion, "例如 v1.2.1", true, 0, 514);
        let can_flash = app.connected && !app.ota_busy && app.ota_file.as_ref().is_some_and(|m| m.valid_size);
        draw_button(app, g, t, Rect::new(c2.x + 212.0, c2.y + 114.0, 96.0, 30.0), "开始升级", Action::OtaStart, 515, 1, can_flash);
        g.text(&app.ota_hint, Rect::new(c2.x + 322.0, c2.y + 114.0, c2.w - 340.0, 30.0), 11.5, 0, false, 0, t.text_muted);

        // 4-step pipeline
        let steps = ["准备", "写入", "提交", "完成"];
        let sw = (c2.w - 32.0 - 24.0) / 4.0;
        for (si, lbl) in steps.iter().enumerate() {
            let sr = Rect::new(c2.x + 16.0 + si as f32 * (sw + 8.0), c2.y + 160.0, sw, 28.0);
            let done = app.ota_stage > si as i8 || app.ota_stage == 3;
            let active = app.ota_stage == si as i8 && app.ota_stage < 3;
            g.fill_round(sr, 7.0, if done { t.ok_bg } else if active { t.accent_soft } else { t.bg_surface_2 });
            g.stroke_round(sr.inset(0.5), 7.0, if done { t.ok.with_a(0.4) } else if active { t.accent.with_a(0.5) } else { t.border }, 1.0);
            g.text(lbl, sr, 11.0, 2, false, 1, if done { t.ok } else if active { t.accent } else { t.text_dim });
        }

        // Progress bar
        let pb = Rect::new(c2.x + 16.0, c2.y + 198.0, c2.w - 32.0, 8.0);
        g.fill_round(pb, 4.0, t.bg_surface_2);
        if app.ota_pct > 0 {
            g.fill_round(Rect::new(pb.x, pb.y, pb.w * app.ota_pct as f32 / 100.0, 8.0), 4.0, t.accent);
        }

        // OTA log box
        let log_r = Rect::new(c2.x + 16.0, c2.y + 220.0, c2.w - 32.0, (c2.h - 236.0).max(80.0));
        g.fill_round(log_r, 8.0, t.bg_log);
        g.stroke_round(log_r.inset(0.5), 8.0, t.border, 1.0);
        g.push_clip(log_r.inset(8.0));
        if app.ota_logs.is_empty() {
            g.text("暂无升级日志", log_r, 11.5, 0, false, 1, t.text_dim);
        } else {
            let start = app.ota_logs.len().saturating_sub(((log_r.h - 16.0) / 18.0) as usize);
            for (li, line) in app.ota_logs.iter().skip(start).enumerate() {
                g.text(line, Rect::new(log_r.x + 10.0, log_r.y + 8.0 + li as f32 * 18.0, log_r.w - 20.0, 18.0), 11.0, 0, true, 0, t.text_muted);
            }
        }
        g.pop_clip();
    } else {
        // Host App Updater pane
        let has_host_notes = !app.host_notes_cache.is_empty();
        let c1_h = if has_host_notes { 340.0 } else { 134.0 };
        let c1 = Rect::new(area.x, cy, area.w, c1_h);
        g.draw_card(c1, 11.0, t);
        g.text(&format!("FF-PowerMeter v{}", updater::SHELL_VERSION), Rect::new(c1.x + 16.0, c1.y + 14.0, 220.0, 24.0), 14.5, 3, true, 0, t.text);
        if app.settings.migrated_from_legacy {
            let pill = Rect::new(c1.x + 230.0, c1.y + 15.0, 112.0, 22.0);
            g.fill_round(pill, 11.0, t.ok_bg);
            g.text("已从 v1.2 迁移", pill, 10.5, 2, false, 1, t.ok);
        }
        let mut bx = c1.x + c1.w - 16.0;
        bx -= 86.0;
        draw_button(app, g, t, Rect::new(bx, c1.y + 38.0, 86.0, 30.0), "检查更新", Action::AppCheck, 520, 0, !app.host_busy);
        if app.host_staged.is_some() {
            bx -= 94.0;
            draw_button(app, g, t, Rect::new(bx, c1.y + 38.0, 86.0, 30.0), "重启生效", Action::AppAction, 521, 1, true);
        } else if app.host_check.as_ref().is_some_and(|c| !c.up_to_date) {
            bx -= 94.0;
            draw_button(app, g, t, Rect::new(bx, c1.y + 38.0, 86.0, 30.0), "下载补丁", Action::AppAction, 521, 1, !app.host_busy);
        }
        if app.host_check.is_some() {
            bx -= 86.0;
            draw_button(app, g, t, Rect::new(bx, c1.y + 38.0, 78.0, 30.0), "更新说明", Action::AppNotes, 522, 0, true);
        }
        let status_w = (bx - (c1.x + 16.0) - 14.0).max(120.0);
        g.text(&app.host_status, Rect::new(c1.x + 16.0, c1.y + 48.0, status_w, 24.0), 12.0, 0, false, 0, t.text_muted);
        let pb = Rect::new(c1.x + 16.0, c1.y + 88.0, c1.w - 32.0, 8.0);
        g.fill_round(pb, 4.0, t.bg_surface_2);
        if let Some(pct) = app.host_dl_pct {
            g.fill_round(Rect::new(pb.x, pb.y, pb.w * pct as f32 / 100.0, 8.0), 4.0, t.accent);
        }
        if !app.host_notes_cache.is_empty() {
            g.text("更新说明", Rect::new(c1.x + 16.0, c1.y + 108.0, 120.0, 18.0), 11.5, 2, false, 0, t.text_muted);
            let nr = Rect::new(c1.x + 16.0, c1.y + 130.0, c1.w - 32.0, 194.0);
            app.host_notes_rect = nr;
            g.fill_round(nr, 8.0, t.bg_log);
            g.stroke_round(nr.inset(0.5), 8.0, t.border, 1.0);
            let total_h = crate::richtext::render_rich_blocks(g, t, nr, &app.host_notes_cache, app.host_notes_scroll);
            app.host_notes_content_h = total_h;
            let max_s = (total_h - nr.h).max(0.0);
            if app.host_notes_scroll > max_s {
                app.host_notes_scroll = max_s;
            }
        } else {
            app.host_notes_rect = Rect::default();
            app.host_notes_content_h = 0.0;
        }

        // Update settings card
        let c2 = Rect::new(area.x, c1.y + c1.h + 12.0, area.w, 184.0);
        g.draw_card(c2, 11.0, t);
        g.text("更新设置", Rect::new(c2.x + 16.0, c2.y + 12.0, 120.0, 22.0), 13.0, 2, false, 0, t.text);
        g.draw_line(c2.x + 16.0, c2.y + 40.0, c2.x + c2.w - 16.0, c2.y + 40.0, t.border.with_a(0.75), 1.0);
        g.text("启动时自动检查更新", Rect::new(c2.x + 16.0, c2.y + 54.0, 240.0, 24.0), 12.0, 0, false, 0, t.text_muted);
        draw_toggle(app, g, t, c2.x + c2.w - 54.0, c2.y + 66.0, app.tgl_auto.value, Action::ToggleAutoCheck, 530);
        g.text("自定义更新源", Rect::new(c2.x + 16.0, c2.y + 96.0, 100.0, 30.0), 12.0, 0, false, 0, t.text_muted);
        let url_x = c2.x + 120.0;
        let reset_x = c2.x + c2.w - 178.0;
        let url_w = (reset_x - 12.0 - url_x).max(160.0);
        draw_field(app, g, t, Rect::new(url_x, c2.y + 96.0, url_w, 30.0), FieldId::UpdBaseUrl, "默认 GitHub Releases", true, 0, 531);
        draw_button(app, g, t, Rect::new(reset_x, c2.y + 96.0, 72.0, 30.0), "恢复默认", Action::UpdReset, 532, 0, true);
        draw_button(app, g, t, Rect::new(c2.x + c2.w - 98.0, c2.y + 96.0, 82.0, 30.0), "保存设置", Action::UpdSave, 533, 1, true);
        if !app.upd_status.0.is_empty() {
            g.text(&app.upd_status.0, Rect::new(c2.x + 16.0, c2.y + 140.0, 280.0, 24.0), 11.5, 1, false, 0, if app.upd_status.1 == 2 { t.err } else { t.ok });
        }
    }
}

fn draw_console(app: &mut App, g: &mut Gfx, t: &Theme, area: Rect) {
    let gap = 12.0;
    let bar = Rect::new(area.x, area.y, area.w, 50.0);
    g.draw_card(bar, 10.0, t);
    g.text("隐藏实时流", Rect::new(bar.x + 14.0, bar.y, 76.0, bar.h), 11.5, 0, false, 0, t.text_muted);
    draw_toggle(app, g, t, bar.x + 90.0, bar.y + 25.0, app.tgl_hide.value, Action::ToggleHideStream, 600);
    draw_button(app, g, t, Rect::new(bar.x + 144.0, bar.y + 10.0, 62.0, 30.0), "清空", Action::ConsoleClear, 601, 0, true);
    g.draw_line(bar.x + 218.0, bar.y + 12.0, bar.x + 218.0, bar.y + bar.h - 12.0, t.border_strong, 1.0);

    // Manual command selector
    let cmd_lbl = MANUAL_CMDS[app.manual_cmd_idx].1;
    let mx = bar.x + 230.0;
    draw_button(app, g, t, Rect::new(mx, bar.y + 10.0, 26.0, 30.0), "<", Action::ManualCmdPrev, 602, 0, true);
    g.fill_round(Rect::new(mx + 30.0, bar.y + 10.0, 128.0, 30.0), 7.0, t.bg_surface_2);
    g.text(cmd_lbl, Rect::new(mx + 34.0, bar.y + 10.0, 120.0, 30.0), 11.0, 1, true, 1, t.text);
    draw_button(app, g, t, Rect::new(mx + 162.0, bar.y + 10.0, 26.0, 30.0), ">", Action::ManualCmdNext, 603, 0, true);
    let send_x = bar.x + bar.w - 86.0;
    let hex_x = mx + 198.0;
    let hex_w = (send_x - 10.0 - hex_x).max(80.0);
    draw_field(app, g, t, Rect::new(hex_x, bar.y + 10.0, hex_w, 30.0), FieldId::ManualHex, "Hex 负载（可选）", true, 0, 604);
    draw_button(app, g, t, Rect::new(send_x, bar.y + 10.0, 74.0, 30.0), "发送指令", Action::ManualSend, 605, 1, app.connected);

    let log_r = Rect::new(area.x, bar.y + bar.h + gap, area.w, (area.y + area.h - bar.y - bar.h - gap).max(160.0));
    g.draw_card(log_r, 11.0, t);
    let inner = log_r.inset(12.0);
    g.fill_round(inner, 8.0, t.bg_log);
    g.push_clip(inner.inset(8.0));
    if app.raw_lines.is_empty() {
        g.text("就绪。", inner, 12.0, 0, true, 1, t.text_dim);
    } else {
        let cap = ((inner.h - 16.0) / 18.0) as usize;
        let start = app.raw_lines.len().saturating_sub(cap);
        for (i, line) in app.raw_lines.iter().skip(start).enumerate() {
            let col = if line.contains(" TX ") { t.accent } else if line.contains("ERR") { t.err } else { t.text_muted };
            g.text(line, Rect::new(inner.x + 10.0, inner.y + 8.0 + i as f32 * 18.0, inner.w - 20.0, 18.0), 11.0, 0, true, 0, col);
        }
    }
    g.pop_clip();
}

fn draw_port_popover(app: &mut App, g: &mut Gfx, t: &Theme, w: f32) {
    let alpha = app.port_menu_spring.value.clamp(0.0, 1.0);
    let (pill, _) = titlebar_pill_layout(w);
    let pw = 340.0_f32.min(pill.w.max(260.0));
    let px = (pill.x + (pill.w - pw) * 0.5).clamp(12.0, (w - pw - 12.0).max(12.0));
    let ph = (app.ports.len().max(1) as f32 * 34.0 + 12.0).min(240.0);
    let r = Rect::new(px, TITLE_H + 4.0 - (1.0 - alpha) * 8.0, pw, ph);
    g.fill_round(Rect::new(r.x, r.y + 6.0, r.w, r.h), 10.0, t.shadow.with_a(0.35 * alpha));
    g.fill_round(r, 10.0, t.bg_surface.with_a(t.bg_surface.3 * alpha));
    g.stroke_round(r.inset(0.5), 10.0, t.border_strong.with_a(t.border_strong.3 * alpha), 1.0);
    if app.ports.is_empty() {
        g.text("未检测到可用串口", r, 11.5, 0, false, 1, t.text_dim.with_a(alpha));
        return;
    }
    let ports_snap: Vec<(String, bool)> = app
        .ports
        .iter()
        .take(6)
        .map(|p| (p.friendly_name.clone(), p.is_likely_device))
        .collect();
    for (i, (fname, likely)) in ports_snap.iter().enumerate() {
        let ir = Rect::new(r.x + 6.0, r.y + 6.0 + i as f32 * 34.0, r.w - 12.0, 30.0);
        let sel = i == app.selected_port;
        let hov = app.hover_key == 700 + i as u32;
        if sel {
            g.fill_round(ir, 6.0, t.accent_soft.with_a(t.accent_soft.3 * alpha));
            g.stroke_round(ir.inset(0.5), 6.0, t.accent.with_a(0.32 * alpha), 1.0);
        } else if hov {
            g.fill_round(ir, 6.0, t.bg_hover.with_a(t.bg_hover.3 * alpha));
        }
        let lbl = if *likely { format!("★ {fname}") } else { fname.clone() };
        let fg = if sel {
            if t.dark { Rgba::hex(0x93C5FD, alpha) } else { t.accent.with_a(alpha) }
        } else {
            t.text.with_a(alpha)
        };
        g.text(&lbl, Rect::new(ir.x + 10.0, ir.y, ir.w - 20.0, ir.h), 11.5, if sel { 2 } else { 0 }, false, 0, fg);
        push_hit(app, ir, Action::SelectPort(i), 700 + i as u32);
    }
}

fn draw_clear_modal(app: &mut App, g: &mut Gfx, t: &Theme, w: f32, h: f32) {
    let a = app.modal_spring.value.clamp(0.0, 1.0);
    let mw = 360.0;
    let mh = 152.0;
    let r = Rect::new((w - mw) * 0.5, (h - mh) * 0.5 + (1.0 - a) * 14.0, mw, mh);
    g.fill_round(r, 12.0, t.bg_surface.with_a(t.bg_surface.3 * a));
    g.stroke_round(r.inset(0.5), 12.0, t.border_strong.with_a(t.border_strong.3 * a), 1.0);
    g.text("确认清空历史记录", Rect::new(r.x + 20.0, r.y + 20.0, mw - 40.0, 24.0), 14.5, 3, false, 0, t.text.with_a(a));
    g.text("清空过程约 10~30 秒，请勿断开 USB。", Rect::new(r.x + 20.0, r.y + 52.0, mw - 40.0, 24.0), 12.0, 0, false, 0, t.text_muted.with_a(a));
    draw_button(app, g, t, Rect::new(r.x + mw - 180.0, r.y + mh - 48.0, 72.0, 30.0), "取消", Action::LogClearCancel, 800, 0, true);
    draw_button(app, g, t, Rect::new(r.x + mw - 96.0, r.y + mh - 48.0, 76.0, 30.0), "确认清空", Action::LogClearConfirm, 801, 3, true);
}

fn draw_connect_modal(app: &mut App, g: &mut Gfx, t: &Theme, w: f32, h: f32) {
    let a = app.connect_modal_spring.value.clamp(0.0, 1.0);

    let list_rows = app.ports.len().clamp(1, 5);
    let has_status = !app.scan_status.is_empty();
    let mw = 448.0;
    let mh = if has_status { 174.0 } else { 150.0 } + list_rows as f32 * 42.0;
    let r = Rect::new((w - mw) * 0.5, (h - mh) * 0.5 + (1.0 - a) * 14.0, mw, mh);

    // Block clicks passing behind the modal card; ignore clicks on card body
    push_hit(app, Rect::new(0.0, 0.0, w, h), Action::CloseConnectModal, 899);
    push_hit(app, r, Action::ModalNoop, 898);

    // Soft layered elevation shadow matching main cards
    g.fill_round(
        Rect::new(r.x - 4.0, r.y + 8.0, r.w + 8.0, r.h + 4.0),
        16.0,
        t.shadow.with_a(if t.dark { 0.34 * a } else { 0.08 * a }),
    );
    g.fill_round(
        Rect::new(r.x - 1.0, r.y + 3.0, r.w + 2.0, r.h + 1.0),
        13.0,
        t.shadow.with_a(if t.dark { 0.24 * a } else { 0.06 * a }),
    );
    g.fill_round(r, 11.0, t.bg_surface.with_a(a));
    g.stroke_round(r.inset(0.5), 11.0, t.border.with_a(t.border.3 * 1.4 * a), 1.0);
    if t.dark {
        g.draw_line(
            r.x + 11.0,
            r.y + 1.0,
            r.x + r.w - 11.0,
            r.y + 1.0,
            Rgba(1.0, 1.0, 1.0, 0.07 * a),
            1.0,
        );
    }

    // Accent top hairline gradient matching hero cards
    g.fill_round_gradient(
        Rect::new(r.x + 1.0, r.y + 0.5, r.w * 0.65, 2.5),
        1.5,
        r.x,
        r.y,
        r.x + r.w * 0.65,
        r.y,
        t.accent.with_a(a),
        t.accent.with_a(0.0),
    );

    // Compact titlebar-matched brand glyph + title
    let badge = Rect::new(r.x + 20.0, r.y + 20.0, 26.0, 26.0);
    g.fill_round_gradient(
        badge,
        7.5,
        badge.x,
        badge.y,
        badge.x + 26.0,
        badge.y + 26.0,
        t.accent.with_a(a),
        Rgba::hex(0x1D4ED8, a),
    );
    g.draw_icon(Icon::Bolt, badge.x + 13.0, badge.y + 13.0, 15.0, Rgba::hex(0xFFFFFF, a), 1.9);
    g.text("连接设备", Rect::new(r.x + 56.0, r.y + 17.0, mw - 120.0, 20.0), 14.0, 3, false, 0, t.text.with_a(a));
    g.text("选择串口以开始实时监控", Rect::new(r.x + 56.0, r.y + 36.0, mw - 120.0, 16.0), 11.0, 0, false, 0, t.text_dim.with_a(a));

    // Quick scan button
    let scan_lbl = if app.scanning_ports { "扫描中..." } else { "快速扫描" };
    draw_button(
        app,
        g,
        t,
        Rect::new(r.x + mw - 94.0, r.y + 20.0, 74.0, 26.0),
        scan_lbl,
        Action::QuickScanPorts,
        900,
        0,
        !app.scanning_ports,
    );

    // Inset port list styled like sidebar & device card
    let box_r = Rect::new(r.x + 20.0, r.y + 66.0, mw - 40.0, list_rows as f32 * 42.0 + 12.0);
    g.fill_round(box_r, 9.0, t.bg_surface_2.with_a(a));
    g.stroke_round(box_r.inset(0.5), 9.0, t.border.with_a(t.border.3 * a), 1.0);

    if app.ports.is_empty() {
        g.text("未检测到可用串口，插入后点右上角快速扫描", box_r, 11.5, 0, false, 1, t.text_dim.with_a(a));
    } else {
        let snap: Vec<(String, String, bool, bool)> = app
            .ports
            .iter()
            .take(5)
            .map(|p| (p.path.clone(), p.note.clone(), p.is_likely_device, p.verified_fw.is_some()))
            .collect();
        for (i, (path, note, likely, verified)) in snap.iter().enumerate() {
            let ir = Rect::new(box_r.x + 6.0, box_r.y + 6.0 + i as f32 * 42.0, box_r.w - 12.0, 38.0);
            let sel = i == app.selected_port;
            let hov = app.hover_key == 910 + i as u32;
            if sel {
                g.fill_round(ir, 8.0, t.accent_soft.with_a(t.accent_soft.3 * a));
                g.stroke_round(ir.inset(0.5), 8.0, t.accent.with_a(0.28 * a), 1.0);
                g.fill_round(Rect::new(ir.x, ir.y + 9.0, 3.0, 20.0), 1.5, t.accent.with_a(a));
            } else if hov {
                g.fill_round(ir, 8.0, t.bg_hover.with_a(t.bg_hover.3 * a));
            }
            let dot_c = if *verified { t.ok } else if sel { t.accent } else { t.text_dim };
            g.fill_circle(ir.x + 17.0, ir.y + 19.0, if sel { 4.2 } else { 3.0 }, dot_c.with_a(if sel || *verified { a } else { 0.45 * a }));
            g.text(
                path,
                Rect::new(ir.x + 30.0, ir.y, 64.0, ir.h),
                12.0,
                3,
                true,
                0,
                (if sel { t.text } else { t.text_muted }).with_a(a),
            );
            g.text(
                note,
                Rect::new(ir.x + 96.0, ir.y, ir.w - 160.0, ir.h),
                11.0,
                0,
                false,
                0,
                (if *verified { t.ok } else { t.text_dim }).with_a(a),
            );
            if *verified || *likely {
                let tag_r = Rect::new(ir.x + ir.w - 56.0, ir.y + 9.0, 46.0, 20.0);
                let tag_bg = if *verified { t.ok_bg } else { t.accent_soft };
                let tag_fg = if *verified { t.ok } else { t.accent };
                g.fill_round(tag_r, 10.0, tag_bg.with_a(tag_bg.3 * a));
                g.text(if *verified { "已识别" } else { "推荐" }, tag_r, 9.5, 2, false, 1, tag_fg.with_a(a));
            }
            push_hit(app, ir, Action::SelectPort(i), 910 + i as u32);
        }
    }

    // Scan result hint line
    if has_status {
        g.text(
            &app.scan_status,
            Rect::new(r.x + 22.0, box_r.y + box_r.h + 12.0, mw - 44.0, 16.0),
            10.5,
            1,
            false,
            0,
            if app.ports.iter().any(|p| p.verified_fw.is_some()) { t.ok.with_a(a) } else { t.text_dim.with_a(a) },
        );
    }

    // Divider & footer actions aligned to main button style (30px height, 7px radius)
    let div_y = r.y + mh - 56.0;
    g.draw_line(r.x + 20.0, div_y, r.x + mw - 20.0, div_y, t.border.with_a(t.border.3 * a), 1.0);
    let by = div_y + 13.0;
    let can_conn = !app.ports.is_empty();
    draw_button(app, g, t, Rect::new(r.x + mw - 196.0, by, 68.0, 30.0), "跳过", Action::CloseConnectModal, 920, 0, true);
    draw_button(app, g, t, Rect::new(r.x + mw - 120.0, by, 100.0, 30.0), "立即连接", Action::ConnectFromModal, 921, 1, can_conn);
}

fn draw_update_popup(app: &mut App, g: &mut Gfx, t: &Theme, w: f32) {
    let a = app.update_popup_spring.value.clamp(0.0, 1.0);
    let pw = 304.0;
    let ph = 104.0;
    let r = Rect::new(w - pw - 16.0, TITLE_H + 12.0 - (1.0 - a) * 12.0, pw, ph);

    push_hit(app, r, Action::ModalNoop, 949);
    g.fill_round(
        Rect::new(r.x - 2.0, r.y + 5.0, r.w + 4.0, r.h + 2.0),
        12.0,
        t.shadow.with_a(if t.dark { 0.36 * a } else { 0.10 * a }),
    );
    g.fill_round(r, 11.0, t.bg_surface.with_a(a));
    g.stroke_round(r.inset(0.5), 11.0, t.accent.with_a(0.45 * a), 1.0);
    g.fill_round(Rect::new(r.x + 1.0, r.y + 12.0, 3.0, r.h - 24.0), 1.5, t.accent.with_a(a));

    g.fill_circle(r.x + 22.0, r.y + 24.0, 8.0, t.accent_soft.with_a(t.accent_soft.3 * a));
    g.draw_icon(Icon::Upload, r.x + 22.0, r.y + 24.0, 10.5, t.accent.with_a(a), 1.6);
    g.text(
        &app.update_popup_title,
        Rect::new(r.x + 38.0, r.y + 13.0, r.w - 72.0, 22.0),
        12.5,
        3,
        false,
        0,
        t.text.with_a(a),
    );
    g.text(
        &app.update_popup_desc,
        Rect::new(r.x + 38.0, r.y + 35.0, r.w - 52.0, 18.0),
        11.0,
        0,
        false,
        0,
        t.text_muted.with_a(a),
    );

    let close_r = Rect::new(r.x + r.w - 30.0, r.y + 8.0, 22.0, 22.0);
    if app.hover_key == 950 {
        g.fill_round(close_r, 6.0, t.bg_hover.with_a(a));
    }
    g.draw_icon(Icon::Close, close_r.x + 11.0, close_r.y + 11.0, 9.0, t.text_dim.with_a(a), 1.4);
    push_hit(app, close_r, Action::DismissUpdatePopup, 950);

    let by = r.y + ph - 38.0;
    draw_button(app, g, t, Rect::new(r.x + r.w - 156.0, by, 60.0, 26.0), "稍后", Action::DismissUpdatePopup, 951, 0, true);
    draw_button(app, g, t, Rect::new(r.x + r.w - 88.0, by, 74.0, 26.0), "去更新", Action::JumpToUpdate, 952, 1, true);
}

fn draw_toasts(app: &App, g: &mut Gfx, t: &Theme, w: f32, h: f32) {
    let mut y = h - 22.0;
    for toast in app.toast_list.iter().rev() {
        let a = toast.slide.value.clamp(0.0, 1.0);
        let tw = 270.0;
        let th = 36.0;
        y -= th;
        let r = Rect::new(w - tw - 18.0 + (1.0 - a) * 28.0, y, tw, th);
        let accent = match toast.tone { 1 => t.ok, 2 => t.err, _ => t.accent };
        g.fill_round(Rect::new(r.x, r.y + 3.0, r.w, r.h), 9.0, t.shadow.with_a(0.32 * a));
        g.fill_round(r, 9.0, t.bg_surface.with_a(a));
        g.stroke_round(r.inset(0.5), 9.0, accent.with_a(0.45 * a), 1.0);
        g.fill_round(Rect::new(r.x + 1.0, r.y + 8.0, 3.0, r.h - 16.0), 1.5, accent.with_a(a));
        g.text(&toast.msg, Rect::new(r.x + 14.0, r.y, r.w - 24.0, r.h), 11.5, 1, false, 0, t.text.with_a(a));
        y -= 8.0;
    }
}

// ==================== Firmware ST7789V 320x172 LCD Mirror ====================

struct LcdCanvas {
    ox: f32,
    oy: f32,
    s: f32,
}

impl LcdCanvas {
    fn new(scr: Rect, scale: f32) -> Self {
        Self { ox: scr.x, oy: scr.y, s: scale }
    }
    fn rect(&self, x: f32, y: f32, w: f32, h: f32) -> Rect {
        Rect::new(self.ox + x * self.s, self.oy + y * self.s, w * self.s, h * self.s)
    }
    fn fill(&self, g: &Gfx, x: f32, y: f32, w: f32, h: f32, c: Rgba) {
        g.fill_rect(self.rect(x, y, w, h), c);
    }
    fn round_box(&self, g: &Gfx, x: f32, y: f32, w: f32, h: f32, r: f32, border: Rgba, fill: Rgba) {
        let rr = self.rect(x, y, w, h);
        let rad = r * self.s;
        g.fill_round(rr, rad, fill);
        g.stroke_round(rr.inset(0.5 * self.s), rad, border, (1.0 * self.s).max(0.75));
    }
    fn text(&self, g: &mut Gfx, txt: &str, x: f32, y: f32, w: f32, h: f32, px: f32, weight: u8, align: u8, c: Rgba) {
        g.text(txt, self.rect(x, y, w, h), (px * self.s).max(5.5), weight, true, align, c);
    }
    fn pips(&self, g: &Gfx, ox: f32, oy: f32, active: u8) {
        for i in 0u8..4 {
            let dx = i as f32 * 9.0 + 3.0;
            self.fill(g, ox + dx, oy + 1.0, 5.0, 2.0, lcd_col::MUTED_GRAY);
        }
        let px = ox + active.min(3) as f32 * 9.0;
        self.fill(g, px, oy, 12.0, 4.0, lcd_col::CYAN);
    }
    fn checkbox(&self, g: &Gfx, x: f32, y: f32, checked: bool, col: Rgba) {
        let rr = self.rect(x, y, 10.0, 10.0);
        g.stroke_round(rr.inset(0.75 * self.s), 2.0 * self.s, col, (1.4 * self.s).max(0.8));
        if checked {
            self.fill(g, x + 3.0, y + 3.0, 4.0, 4.0, col);
        }
    }
}

/// Mirror of firmware `fmt_fixed_3` (ui_frme.c:11-39).
fn lcd_fmt_fixed_3(mv_or_ma: u32) -> String {
    let whole = (mv_or_ma / 1000).min(999);
    let frac = mv_or_ma % 1000;
    if whole >= 100 {
        format!("{whole}.{}{}", (frac / 100) % 10, (frac / 10) % 10)
    } else {
        format!("{whole}.{frac:03}")
    }
}

/// Mirror of firmware `fmt_power_mw` (ui_frme.c:41-75).
fn lcd_fmt_power_mw(abs_mw: u32) -> String {
    let whole = abs_mw / 1000;
    let frac = abs_mw % 1000;
    if whole >= 1000 {
        format!("{}.{}", whole.min(9999), (frac / 100) % 10)
    } else if whole >= 10 {
        format!("{whole}.{:02}", frac / 10)
    } else {
        format!("{whole}.{frac:03}")
    }
}

fn lcd_fmt_u_dec2(milli: u32) -> String {
    let w = milli / 1000;
    let f = (milli % 1000) / 10;
    if w >= 10 {
        format!("{}.{}", w.min(99), f / 10)
    } else {
        format!("{w}.{f:02}")
    }
}

/// Mirror of firmware `fmt_energy` (ui_frme.c:96-105).
fn lcd_fmt_energy(mah: u32, mwh: u32) -> String {
    format!("{}Ah {}Wh", lcd_fmt_u_dec2(mah), lcd_fmt_u_dec2(mwh))
}

/// Mirror of firmware `fmt_temp` (ui_frme.c:107-120), integer-truncated toward zero.
fn lcd_fmt_temp_c(temp_01c: i16) -> String {
    let mut deg = (temp_01c as i32) / 10;
    let neg = deg < 0;
    if neg {
        deg = -deg;
    }
    deg = deg.min(99);
    if neg { format!("-{deg}°C") } else { format!("{deg}°C") }
}

/// Mirror of firmware `ui_fmt_resistance` + `to_ohm_display` (ui_frme.c:122-143, 576-592).
fn lcd_fmt_resistance(r_mohm: u32, is_null: bool) -> String {
    if is_null || r_mohm == 0 {
        return "OPEN".into();
    }
    if r_mohm >= 1_000_000 {
        let kohm = r_mohm / 1000;
        format!("{}.{}kΩ", kohm / 1000, (kohm % 1000) / 100)
    } else if r_mohm >= 1000 {
        let whole = r_mohm / 1000;
        let frac = (r_mohm % 1000) / 10;
        if whole >= 100 {
            format!("{whole}.{}Ω", frac / 10)
        } else {
            format!("{whole}.{frac:02}Ω")
        }
    } else {
        format!("{r_mohm}mΩ")
    }
}

/// Mirror of firmware `fmt_wave_val` for all 4 channels (ui_frme.c:1394-1436).
fn lcd_fmt_wave_val(val: u32, ch: u8, with_unit: bool) -> String {
    match ch {
        0 => {
            let w = val / 1000;
            let f = val % 1000;
            let suffix = if with_unit { "W" } else { "" };
            if w >= 100 { format!("{w}.{}{suffix}", f / 100) } else { format!("{w}.{:02}{suffix}", f / 10) }
        }
        1 => {
            let w = val / 1000;
            let f = (val % 1000) / 10;
            if with_unit { format!("{w}.{f:02}A") } else { format!("{w}.{f:02}") }
        }
        2 => {
            let w = val / 1000;
            let f = (val % 1000) / 10;
            if with_unit { format!("{w}.{f:02}V") } else { format!("{w}.{f:02}") }
        }
        3 => {
            let v = val.min(9999);
            if with_unit { format!("{}.{}°C", v / 10, v % 10) } else { format!("{}.{}", v / 10, v % 10) }
        }
        _ => String::new(),
    }
}

/// Mirror of firmware `ui_fmt_uptime` (ui_frme.c:145-151).
fn lcd_fmt_uptime(seconds: u32) -> String {
    let h = (seconds / 3600) % 100;
    let m = (seconds / 60) % 60;
    let s = seconds % 60;
    format!("{h:02}:{m:02}:{s:02}")
}

/// Mirror of firmware `meter_engine.c:206-217` integer-truncated VP percentage.
fn lcd_vp_pct(v_mv: u16, vp_min_mv: u16, vp_max_mv: u16) -> u8 {
    if vp_max_mv <= vp_min_mv {
        return 0;
    }
    if v_mv <= vp_min_mv {
        0
    } else if v_mv >= vp_max_mv {
        100
    } else {
        (((v_mv as u32 - vp_min_mv as u32) * 100) / (vp_max_mv as u32 - vp_min_mv as u32)) as u8
    }
}

fn mirror_sample(app: &App) -> Option<&crate::protocol::LiveSample> {
    app.mirror_hold_sample.as_ref().or(app.latest_live.as_ref())
}

fn lcd_effective_badge(app: &App) -> (&'static str, Rgba) {
    let Some(s) = mirror_sample(app) else {
        return ("OFF", lcd_col::MUTED_GRAY);
    };
    if s.has_ext {
        if s.hold_active {
            return ("HOLD", lcd_col::AMBER);
        }
        if s.ui_state == 2 {
            return ("ERR", lcd_col::RED);
        }
        return match s.badge_code {
            5 => ("OP", lcd_col::YELLOW),
            4 => ("UV", lcd_col::ORANGE),
            3 => ("OT", lcd_col::ORANGE),
            2 => ("OC", lcd_col::YELLOW),
            1 => ("OV", lcd_col::YELLOW),
            _ if s.ui_state == 1 => ("WARN", lcd_col::YELLOW),
            _ => ("RUN", lcd_col::GREEN),
        };
    }
    let fl = s.flags;
    let is_err = (fl & (flags::ERR_INA226 | flags::ERR_LM75) != 0)
        || s.voltage_mv > 36_000
        || s.current_ma.unsigned_abs() > 80_000
        || s.temp_01c > 800;
    if fl & flags::DISPLAY_HOLD != 0 {
        ("HOLD", lcd_col::AMBER)
    } else if is_err {
        ("ERR", lcd_col::RED)
    } else if fl & flags::OC != 0 {
        ("OC", lcd_col::YELLOW)
    } else if fl & flags::OP != 0 {
        ("OP", lcd_col::YELLOW)
    } else if fl & flags::OV != 0 {
        ("OV", lcd_col::YELLOW)
    } else if fl & flags::UV != 0 {
        ("UV", lcd_col::ORANGE)
    } else if fl & flags::OT != 0 {
        ("OT", lcd_col::ORANGE)
    } else {
        ("RUN", lcd_col::GREEN)
    }
}

fn lcd_temp_color(temp_01c: i16, otp_01c: i16) -> Rgba {
    if temp_01c >= otp_01c {
        lcd_col::RED
    } else if temp_01c >= 500 {
        lcd_col::ORANGE
    } else {
        lcd_col::WHITE
    }
}

fn draw_lcd_toast(app: &App, g: &mut Gfx, c: &LcdCanvas) {
    let Some(s) = mirror_sample(app) else { return; };
    if !s.has_ext || !s.toast_active {
        return;
    }
    let (txt, col) = match s.toast_code {
        crate::protocol::toast_code::ROT => ("ROT", lcd_col::CYAN),
        crate::protocol::toast_code::RST => ("RST", lcd_col::GREEN),
        crate::protocol::toast_code::CLR => ("CLR", lcd_col::GREEN),
        crate::protocol::toast_code::SAVED => ("SAVED", lcd_col::GREEN),
        _ => return,
    };
    let tw = ((txt.len() as f32) * 8.0 + 24.0).clamp(66.0, 140.0);
    let tx = (320.0 - tw) * 0.5;
    c.fill(g, (tx - 2.0).max(0.0), 2.0, (tw + 4.0).min(320.0), 24.0, lcd_col::BLACK);
    c.round_box(g, tx, 4.0, tw, 20.0, 5.0, col, lcd_col::NAVY_FILL);
    c.text(g, txt, tx, 4.0, tw, 20.0, 10.5, 3, 1, col);
}

fn draw_lcd_mirror(app: &App, g: &mut Gfx, scr: Rect, scale: f32, page_idx: u8) {
    let c = LcdCanvas::new(scr, scale);
    g.push_clip(scr);
    g.fill_rect(scr, lcd_col::BLACK);

    match page_idx {
        1 => draw_lcd_stats(app, g, &c),
        2 => draw_lcd_wave(app, g, &c),
        3 => draw_lcd_set(app, g, &c),
        _ => draw_lcd_main(app, g, &c),
    }
    draw_lcd_toast(app, g, &c);

    g.pop_clip();
}

fn lcd_fmt_main_mid(s: &crate::protocol::LiveSample, v_min_mv: u16, i_max_ma: u32, p_max_mw: u32) -> (String, Rgba) {
    match s.main_sub {
        1 => {
            let p_w = p_max_mw / 1000;
            let i_w = i_max_ma / 1000;
            let i_d = (i_max_ma % 1000) / 100;
            let txt = if p_w >= 1000 {
                format!("PK{}.{}k {}.{}A", p_w / 1000, (p_w % 1000) / 100, i_w, i_d)
            } else {
                format!("PK{p_w}W {i_w}.{i_d}A")
            };
            (txt, lcd_col::CYAN)
        }
        2 => {
            let is_null = s.flags & flags::DEADBAND_NULL != 0;
            let abs_i = s.current_ma.unsigned_abs();
            let r_mohm = if is_null || abs_i == 0 {
                0
            } else {
                ((s.voltage_mv as u64 * 1000) / abs_i as u64).min(9_999_999) as u32
            };
            let r_disp = lcd_fmt_resistance(r_mohm, is_null);
            let txt = format!("{r_disp} {}.{}V", v_min_mv / 1000, (v_min_mv % 1000) / 100);
            (txt, lcd_col::ORANGE)
        }
        _ => (lcd_fmt_energy(s.mah, s.mwh), lcd_col::DIM_GRAY),
    }
}

fn draw_lcd_main(app: &App, g: &mut Gfx, c: &LcdCanvas) {
    // Left channel capsules (ui_frme.c:979-986)
    c.round_box(g, 8.0, 5.0, 66.0, 34.0, 7.0, lcd_col::ORANGE, lcd_col::NAVY_FILL);
    c.text(g, "U/V", 8.0, 5.0, 66.0, 34.0, 15.5, 3, 1, lcd_col::WHITE);
    c.round_box(g, 8.0, 44.0, 66.0, 34.0, 7.0, lcd_col::GREEN, lcd_col::NAVY_FILL);
    c.text(g, "I/A", 8.0, 44.0, 66.0, 34.0, 15.5, 3, 1, lcd_col::WHITE);
    c.round_box(g, 8.0, 83.0, 66.0, 34.0, 7.0, lcd_col::BLUE, lcd_col::NAVY_FILL);
    c.text(g, "P/W", 8.0, 83.0, 66.0, 34.0, 15.5, 3, 1, lcd_col::WHITE);

    // Right status tiles (ui_frme.c:988-990)
    c.round_box(g, 252.0, 5.0, 60.0, 34.0, 7.0, lcd_col::TILE_EDGE, lcd_col::TILE_FILL);
    c.round_box(g, 252.0, 44.0, 60.0, 34.0, 7.0, lcd_col::TILE_EDGE, lcd_col::TILE_FILL);
    c.round_box(g, 252.0, 83.0, 60.0, 34.0, 7.0, lcd_col::TILE_EDGE, lcd_col::TILE_FILL);

    // Dividers (ui_frme.c:999-1003)
    c.fill(g, 8.0, 130.0, 304.0, 1.0, lcd_col::TILE_EDGE);
    c.fill(g, 78.0, 135.0, 1.0, 30.0, lcd_col::TILE_EDGE);
    c.fill(g, 198.0, 135.0, 1.0, 30.0, lcd_col::TILE_EDGE);
    c.fill(g, 250.0, 135.0, 1.0, 30.0, lcd_col::TILE_EDGE);

    let (b_txt, b_col) = lcd_effective_badge(app);

    if let Some(s) = mirror_sample(app) {
        let fl = s.flags;
        let is_null = fl & flags::DEADBAND_NULL != 0;
        let is_rev = fl & flags::REV_CURRENT != 0;
        let is_err = if s.has_ext {
            s.ui_state == 2
        } else {
            (fl & (flags::ERR_INA226 | flags::ERR_LM75) != 0)
                || s.voltage_mv > 36_000
                || s.current_ma.unsigned_abs() > 80_000
                || s.temp_01c > 800
        };
        let flash_ok = if s.has_ext {
            s.flash_ok
        } else {
            app.device_info.as_ref().is_none_or(|d| d.flash_ok) && (fl & flags::ERR_FLASH == 0)
        };
        let log_paused = if s.has_ext { s.log_paused } else { fl & flags::LOG_PAUSED != 0 };

        let u_str = lcd_fmt_fixed_3(s.voltage_mv as u32);
        let (i_str, p_str) = if is_null {
            ("0.000".to_string(), "0.000".to_string())
        } else {
            (lcd_fmt_fixed_3(s.current_ma.unsigned_abs()), lcd_fmt_power_mw(s.power_mw.unsigned_abs()))
        };
        let u_col = if fl & flags::OV != 0 {
            lcd_col::YELLOW
        } else if fl & flags::UV != 0 {
            lcd_col::ORANGE
        } else {
            lcd_col::WHITE
        };
        let i_col = if is_null {
            lcd_col::MUTED_GRAY
        } else if fl & flags::OC != 0 {
            lcd_col::YELLOW
        } else if is_rev {
            lcd_col::ORANGE
        } else {
            lcd_col::WHITE
        };
        let p_col = if is_err {
            lcd_col::RED
        } else if fl & flags::OP != 0 {
            lcd_col::YELLOW
        } else if is_null {
            lcd_col::MUTED_GRAY
        } else {
            lcd_col::WHITE
        };

        c.text(g, &u_str, 80.0, 5.0, 162.0, 34.0, 29.0, 3, 2, u_col);
        c.text(g, &i_str, 80.0, 44.0, 162.0, 34.0, 29.0, 3, 2, i_col);
        c.text(g, &p_str, 80.0, 83.0, 162.0, 34.0, 29.0, 3, 2, p_col);

        // Tile 1: direction
        let (t1, t1_col) = if is_null {
            ("---", lcd_col::MUTED_GRAY)
        } else if is_rev {
            ("<<<", lcd_col::ORANGE)
        } else {
            (">>>", lcd_col::GREEN)
        };
        c.text(g, t1, 252.0, 5.0, 60.0, 34.0, 14.0, 3, 1, t1_col);

        // Tile 2: USB connected
        if app.connected {
            c.text(g, "USB", 252.0, 44.0, 60.0, 34.0, 14.0, 3, 1, lcd_col::CYAN);
        }

        // Tile 3: Logger status (ui_frme.c:1116-1123)
        let t3 = if !flash_ok {
            Some(("NOFL", lcd_col::RED))
        } else if log_paused {
            Some(("STOP", lcd_col::AMBER))
        } else if fl & flags::LOG_ACTIVE != 0 {
            Some(("REC", lcd_col::GREEN))
        } else {
            None
        };
        if let Some((txt, col)) = t3 {
            c.text(g, txt, 252.0, 83.0, 60.0, 34.0, 13.0, 3, 1, col);
        }

        // VP bar with firmware solid color thresholds (ui_frme.c:1037-1038)
        let vp = if s.has_ext {
            s.vp_pct
        } else {
            lcd_vp_pct(s.voltage_mv, app.cfg.vp_min_mv, app.cfg.vp_max_mv)
        };
        let vp_w = (304.0 * vp as f32 / 100.0).floor();
        let vp_col = if vp >= 80 {
            lcd_col::GREEN
        } else if vp >= 30 {
            lcd_col::CYAN
        } else {
            lcd_col::ORANGE
        };
        c.fill(g, 8.0, 122.0, 304.0, 4.0, lcd_col::GRID_DARK);
        if vp_w > 0.0 {
            c.fill(g, 8.0, 122.0, vp_w, 4.0, vp_col);
        }

        // Bottom strip (middle cell mirrors main_sub: Energy / Peak / Load)
        c.text(g, &format!("VP {vp}%"), 8.0, 136.0, 68.0, 18.0, 11.5, 2, 0, lcd_col::WHITE);
        let (v_min_mv, i_max_ma, p_max_mw) = if s.has_ext {
            (s.v_min_mv, s.i_max_ma, s.p_max_mw)
        } else {
            (
                (app.stats.v_min.max(0.0) * 1000.0).round() as u16,
                (app.stats.i_max.max(0.0) * 1000.0).round() as u32,
                (app.stats.p_max.max(0.0) * 1000.0).round() as u32,
            )
        };
        let (mid_txt, mid_col) = lcd_fmt_main_mid(s, v_min_mv, i_max_ma, p_max_mw);
        c.text(g, &mid_txt, 82.0, 137.0, 112.0, 26.0, 11.0, 2, 0, mid_col);
        c.text(
            g,
            &lcd_fmt_temp_c(s.temp_01c),
            200.0,
            138.0,
            49.0,
            24.0,
            13.0,
            2,
            1,
            lcd_temp_color(s.temp_01c, app.cfg.otp_01c),
        );
    } else {
        c.text(g, "--.---", 80.0, 5.0, 162.0, 34.0, 29.0, 3, 2, lcd_col::MUTED_GRAY);
        c.text(g, "--.---", 80.0, 44.0, 162.0, 34.0, 29.0, 3, 2, lcd_col::MUTED_GRAY);
        c.text(g, "--.---", 80.0, 83.0, 162.0, 34.0, 29.0, 3, 2, lcd_col::MUTED_GRAY);
        c.text(g, "---", 252.0, 5.0, 60.0, 34.0, 14.0, 3, 1, lcd_col::MUTED_GRAY);
        c.fill(g, 8.0, 122.0, 304.0, 4.0, lcd_col::GRID_DARK);
        c.text(g, "VP --%", 8.0, 136.0, 68.0, 18.0, 11.5, 2, 0, lcd_col::MUTED_GRAY);
        c.text(g, "0.00Ah 0.00Wh", 82.0, 137.0, 112.0, 26.0, 11.0, 2, 0, lcd_col::MUTED_GRAY);
        c.text(g, "--°C", 200.0, 138.0, 49.0, 24.0, 13.0, 2, 1, lcd_col::MUTED_GRAY);
    }

    c.pips(g, 22.0, 160.0, 0);
    c.round_box(g, 254.0, 137.0, 58.0, 26.0, 6.0, b_col, lcd_col::NAVY_FILL);
    c.text(g, b_txt, 254.0, 137.0, 58.0, 26.0, 13.0, 3, 1, b_col);
}

fn draw_lcd_stats(app: &App, g: &mut Gfx, c: &LcdCanvas) {
    let (b_txt, b_col) = lcd_effective_badge(app);
    let ms = mirror_sample(app);
    c.round_box(g, 8.0, 4.0, 58.0, 20.0, 5.0, lcd_col::CYAN, lcd_col::NAVY_FILL);
    c.text(g, "STATS", 8.0, 4.0, 58.0, 20.0, 10.5, 2, 1, lcd_col::CYAN);

    let up_s = ms.map(|s| if s.has_ext { s.session_s } else { s.uptime_s as u32 }).unwrap_or(0);
    c.text(g, &format!("TIME {}", lcd_fmt_uptime(up_s)), 74.0, 5.0, 132.0, 18.0, 10.5, 2, 0, lcd_col::DIM_GRAY);
    c.round_box(g, 252.0, 4.0, 60.0, 20.0, 5.0, b_col, lcd_col::NAVY_FILL);
    c.text(g, b_txt, 252.0, 4.0, 60.0, 20.0, 10.5, 3, 1, b_col);
    c.fill(g, 8.0, 27.0, 304.0, 1.0, lcd_col::TILE_EDGE);

    let (v_max, i_max, p_max, v_min, p_avg, tmax_s, tmax_col) = if let Some(s) = ms.filter(|x| x.has_ext) {
        (
            format!("{}V", lcd_fmt_fixed_3(s.v_max_mv as u32)),
            format!("{}A", lcd_fmt_fixed_3(s.i_max_ma)),
            format!("{}W", lcd_fmt_power_mw(s.p_max_mw)),
            format!("{}V", lcd_fmt_fixed_3(s.v_min_mv as u32)),
            format!("{}W", lcd_fmt_power_mw(s.p_avg_mw)),
            lcd_fmt_temp_c(s.t_max_01c),
            lcd_temp_color(s.t_max_01c, app.cfg.otp_01c),
        )
    } else {
        let has = app.stats.has;
        let p_avg_mw = if app.stats.cnt > 0 { ((app.stats.p_sum / app.stats.cnt as f64).max(0.0) * 1000.0).round() as u32 } else { 0 };
        let (ts, tc) = if app.stats.t_max.is_finite() {
            let t01 = (app.stats.t_max * 10.0).round() as i16;
            (lcd_fmt_temp_c(t01), lcd_temp_color(t01, app.cfg.otp_01c))
        } else {
            ("--°C".into(), lcd_col::WHITE)
        };
        (
            if has { format!("{}V", lcd_fmt_fixed_3((app.stats.v_max.max(0.0) * 1000.0).round() as u32)) } else { "--".into() },
            if has { format!("{}A", lcd_fmt_fixed_3((app.stats.i_max.max(0.0) * 1000.0).round() as u32)) } else { "--".into() },
            if has { format!("{}W", lcd_fmt_power_mw((app.stats.p_max.max(0.0) * 1000.0).round() as u32)) } else { "--".into() },
            if has { format!("{}V", lcd_fmt_fixed_3((app.stats.v_min.max(0.0) * 1000.0).round() as u32)) } else { "--".into() },
            if has { format!("{}W", lcd_fmt_power_mw(p_avg_mw)) } else { "--".into() },
            ts,
            tc,
        )
    };
    let r_load = ms.map(|s| {
        let is_null = s.flags & flags::DEADBAND_NULL != 0;
        let abs_i = s.current_ma.unsigned_abs();
        let r_mohm = if is_null || abs_i == 0 {
            0
        } else {
            ((s.voltage_mv as u64 * 1000) / abs_i as u64).min(9_999_999) as u32
        };
        lcd_fmt_resistance(r_mohm, is_null)
    }).unwrap_or_else(|| "OPEN".into());

    let cards = [
        (8.0, 31.0, "V MAX", lcd_col::ORANGE, v_max),
        (111.0, 31.0, "I MAX", lcd_col::GREEN, i_max),
        (214.0, 31.0, "P MAX", lcd_col::BLUE, p_max),
        (8.0, 77.0, "V MIN", lcd_col::ORANGE_DIM, v_min),
        (111.0, 77.0, "P AVG", lcd_col::CYAN, p_avg),
        (214.0, 77.0, "R LOAD", lcd_col::PURPLE, r_load),
    ];
    for (x, y, label, col, val) in cards {
        c.round_box(g, x, y, 98.0, 41.0, 6.0, col, lcd_col::CARD_FILL);
        c.text(g, label, x + 8.0, y + 3.0, 82.0, 14.0, 10.5, 2, 0, col);
        c.text(g, &val, x + 8.0, y + 18.0, 84.0, 19.0, 13.0, 3, 0, lcd_col::WHITE);
    }

    c.round_box(g, 8.0, 123.0, 304.0, 25.0, 5.0, lcd_col::TILE_EDGE, lcd_col::NAVY_FILL);
    let energy = ms.map(|s| lcd_fmt_energy(s.mah, s.mwh)).unwrap_or_else(|| "0.00Ah 0.00Wh".into());
    c.text(g, &format!("{energy}  |  TMAX "), 14.0, 124.0, 206.0, 23.0, 10.5, 2, 2, lcd_col::WHITE);
    c.text(g, &tmax_s, 220.0, 124.0, 86.0, 23.0, 10.5, 2, 0, tmax_col);

    c.pips(g, 8.0, 159.0, 1);
    c.text(g, "K1:PAGE  K1L:HOLD  K2L:RST", 96.0, 153.0, 216.0, 14.0, 10.0, 1, 2, lcd_col::MUTED_GRAY);
}

fn draw_lcd_wave(app: &App, g: &mut Gfx, c: &LcdCanvas) {
    let (b_txt, b_col) = lcd_effective_badge(app);
    let ms = mirror_sample(app);
    let ch = ms.map(|s| s.wave_ch.min(3)).unwrap_or(0);
    let slow = ms.is_some_and(|s| s.wave_slow);
    let (ch_name, ch_col, min_sp) = match ch {
        1 => ("I/A", lcd_col::GREEN, 50u32),
        2 => ("U/V", lcd_col::ORANGE, 200u32),
        3 => ("T/C", lcd_col::RED, 20u32),
        _ => ("P/W", lcd_col::BLUE, 100u32),
    };
    c.round_box(g, 8.0, 4.0, 48.0, 20.0, 5.0, ch_col, lcd_col::NAVY_FILL);
    c.text(g, ch_name, 8.0, 4.0, 48.0, 20.0, 10.5, 2, 1, ch_col);

    let ring = if slow { &app.wave_slow_points } else { &app.wave_fast_points };
    let extract = |pt: &ChartPt| -> u32 {
        match ch {
            1 => (pt.i.abs() * 1000.0).round() as u32,
            2 => (pt.u.max(0.0) * 1000.0).round() as u32,
            3 => (pt.t.max(0.0) * 10.0).round() as u32,
            _ => (pt.p.abs() * 1000.0).round() as u32,
        }
    };
    let latest_val = ring.back().map(extract).unwrap_or_else(|| {
        ms.map(|s| match ch {
            1 => s.current_ma.unsigned_abs(),
            2 => s.voltage_mv as u32,
            3 => s.temp_01c.max(0) as u32,
            _ => s.power_mw.unsigned_abs(),
        }).unwrap_or(0)
    });
    c.text(g, &lcd_fmt_wave_val(latest_val, ch, true), 64.0, 5.0, 122.0, 18.0, 13.5, 3, 0, ch_col);
    c.round_box(g, 194.0, 4.0, 50.0, 20.0, 5.0, lcd_col::TILE_EDGE, lcd_col::NAVY_FILL);
    c.text(g, if slow { "120s" } else { "12s" }, 194.0, 4.0, 50.0, 20.0, 10.5, 2, 1, lcd_col::WHITE);
    c.round_box(g, 252.0, 4.0, 60.0, 20.0, 5.0, b_col, lcd_col::NAVY_FILL);
    c.text(g, b_txt, 252.0, 4.0, 60.0, 20.0, 10.5, 3, 1, b_col);

    // Outer plot frame (ui_frme.c:1458)
    c.round_box(g, 8.0, 28.0, 304.0, 118.0, 6.0, lcd_col::TILE_EDGE, lcd_col::BLACK);

    // Plot area: x=64, y=34, w=240, h=106 (ui_frme.c:249-252)
    let (px, py, pw, ph) = (64.0, 34.0, 240.0, 106.0);
    for gy in [0.0, ph * 0.25, ph * 0.5, ph * 0.75] {
        c.fill(g, px, py + gy, pw, 1.0, lcd_col::GRID_DARK);
    }
    c.fill(g, px, py + ph - 1.0, pw, 1.0, lcd_col::TILE_EDGE);
    for gx in [40.0, 80.0, 120.0, 160.0, 200.0] {
        let mut yy = 0.0;
        while yy < ph - 2.0 {
            c.fill(g, px + gx, py + yy, 1.0, 2.0, lcd_col::GRID_DARK);
            yy += 6.0;
        }
    }

    let samples: Vec<u32> = ring.iter().map(extract).collect();
    let (vmin, vmax) = if samples.is_empty() {
        (0u32, min_sp)
    } else {
        let mut lo = u32::MAX;
        let mut hi = 0u32;
        for &v in &samples {
            lo = lo.min(v);
            hi = hi.max(v);
        }
        let raw_sp = hi.saturating_sub(lo);
        if raw_sp < min_sp {
            let mid = lo + raw_sp / 2;
            let nlo = mid.saturating_sub(min_sp / 2);
            (nlo, nlo + min_sp)
        } else {
            let pad = (raw_sp / 8).max(1);
            (lo.saturating_sub(pad), hi.saturating_add(pad))
        }
    };
    let span = vmax.saturating_sub(vmin).max(min_sp);
    c.text(g, &lcd_fmt_wave_val(vmax, ch, false), 11.0, 32.0, 49.0, 14.0, 9.5, 1, 2, lcd_col::DIM_GRAY);
    c.text(g, &lcd_fmt_wave_val(vmin + span / 2, ch, false), 11.0, 79.0, 49.0, 14.0, 9.5, 1, 2, lcd_col::MUTED_GRAY);
    c.text(g, &lcd_fmt_wave_val(vmin, ch, false), 11.0, 126.0, 49.0, 14.0, 9.5, 1, 2, lcd_col::DIM_GRAY);

    if samples.len() >= 2 {
        let n = samples.len();
        let x_step = pw / 119.0;
        let mut pts = Vec::with_capacity(n);
        for (idx, &v) in samples.iter().enumerate() {
            let xx = c.ox + (px + pw - (n - 1 - idx) as f32 * x_step) * c.s;
            let norm = (v.saturating_sub(vmin) as f32 / span as f32).clamp(0.0, 1.0);
            let yy = c.oy + (py + (ph - 3.0) - norm * (ph - 5.0)) * c.s;
            pts.push((xx, yy));
        }
        let base_y = c.oy + (py + ph - 1.0) * c.s;
        g.draw_spline(
            &pts,
            ch_col,
            (1.3 * c.s).max(0.9),
            Some((base_y, ch_col.with_a(0.22), ch_col.with_a(0.08))),
            false,
        );
    }

    c.pips(g, 8.0, 159.0, 2);
    c.text(g, "K1:PAGE  K2:CH  K2L:TIME", 96.0, 153.0, 216.0, 14.0, 10.0, 1, 2, lcd_col::MUTED_GRAY);
}

fn draw_lcd_set(app: &App, g: &mut Gfx, c: &LcdCanvas) {
    let ms = mirror_sample(app);
    let has_ext = ms.is_some_and(|s| s.has_ext);
    let cfg_dirty = if has_ext { ms.is_some_and(|s| s.cfg_dirty) } else { app.cfg_dirty };
    let active_row = ms.map(|s| s.set_item.min(7) as usize).unwrap_or(0);
    let flash_ok = if has_ext {
        ms.is_some_and(|s| s.flash_ok)
    } else {
        app.device_info.as_ref().is_none_or(|d| d.flash_ok)
            && app.latest_live.as_ref().is_none_or(|s| s.flags & flags::ERR_FLASH == 0)
    };
    let log_paused = if has_ext {
        ms.is_some_and(|s| s.log_paused)
    } else {
        app.latest_live.as_ref().is_some_and(|s| s.flags & flags::LOG_PAUSED != 0)
    };
    let clr_toast = has_ext && ms.is_some_and(|s| s.toast_active && s.toast_code == crate::protocol::toast_code::CLR);

    c.round_box(g, 8.0, 4.0, 58.0, 20.0, 5.0, lcd_col::CYAN, lcd_col::NAVY_FILL);
    c.text(g, "SETUP", 8.0, 4.0, 58.0, 20.0, 10.5, 2, 1, lcd_col::CYAN);
    c.text(
        g,
        if cfg_dirty { "*UNSAVED" } else { "SAVED" },
        74.0,
        5.0,
        96.0,
        18.0,
        10.5,
        2,
        0,
        if cfg_dirty { lcd_col::AMBER } else { lcd_col::GREEN },
    );

    let ver = app.device_info.as_ref().map(|d| d.fw_version.as_str()).unwrap_or("--");
    let hdr = if !flash_ok {
        format!("{ver} NOFL{}", if app.connected { " USB" } else { "" })
    } else if app.connected {
        format!("{ver} USB")
    } else {
        ver.to_string()
    };
    c.text(g, &hdr, 174.0, 5.0, 138.0, 18.0, 10.5, 2, 2, if flash_ok { lcd_col::DIM_GRAY } else { lcd_col::RED });
    c.fill(g, 8.0, 27.0, 304.0, 1.0, lcd_col::TILE_EDGE);

    let bl = app.cfg.backlight_pct.min(100);
    let buz_on = (app.cfg.buzzer_flags & crate::protocol::buzzer_flags::DIS_ALL) == 0;
    let rows: [(&str, String, Rgba, Option<bool>); 8] = [
        ("BACKLIGHT", format!("{bl}%"), lcd_col::ORANGE, None),
        ("ROTATION", if app.cfg.lcd_rotation != 0 { "180°".into() } else { "0°".into() }, lcd_col::WHITE, None),
        ("COLOR INV", if app.cfg.lcd_invert != 0 { "ON".into() } else { "OFF".into() }, if app.cfg.lcd_invert != 0 { lcd_col::GREEN } else { lcd_col::DIM_GRAY }, Some(app.cfg.lcd_invert != 0)),
        ("BOOT ANIM", if app.cfg.boot_anim_disable == 0 { "ON".into() } else { "OFF".into() }, if app.cfg.boot_anim_disable == 0 { lcd_col::GREEN } else { lcd_col::DIM_GRAY }, Some(app.cfg.boot_anim_disable == 0)),
        ("BUZZER", if buz_on { "ON".into() } else { "OFF".into() }, if buz_on { lcd_col::GREEN } else { lcd_col::DIM_GRAY }, Some(buz_on)),
        ("DATA LOG", if !flash_ok { "NO FLASH".into() } else if log_paused { "STOP".into() } else { "ON".into() }, if !flash_ok { lcd_col::RED } else if log_paused { lcd_col::AMBER } else { lcd_col::GREEN }, if flash_ok { Some(!log_paused) } else { None }),
        ("RESET DATA", if clr_toast { "CLEARED".into() } else { "PRESS K2".into() }, if clr_toast { lcd_col::GREEN } else { lcd_col::CYAN }, None),
        ("SAVE & EXIT", "-> MAIN".into(), lcd_col::GREEN, None),
    ];

    for (r, (lbl, val, vcol, chk)) in rows.iter().enumerate() {
        let y = 30.0 + r as f32 * 15.0;
        let active = r == active_row;
        if active {
            c.fill(g, 8.0, y, 295.0, 14.0, lcd_col::TILE_FILL);
            c.fill(g, 8.0, y, 3.0, 14.0, lcd_col::CYAN);
        }
        c.text(g, lbl, 18.0, y, 114.0, 14.0, 9.5, 2, 0, if active { lcd_col::WHITE } else { lcd_col::DIM_GRAY });
        if r == 0 {
            c.fill(g, 136.0, y + 4.0, 108.0, 5.0, lcd_col::GRID_DARK);
            let fw = (108.0 * bl as f32 / 100.0).floor();
            if fw > 0.0 {
                c.fill(g, 136.0, y + 4.0, fw, 5.0, lcd_col::ORANGE);
            }
        } else if let Some(on) = chk {
            let chk_x = 297.0 - (val.len() as f32 * 7.0) - 16.0;
            c.checkbox(g, chk_x, y + 2.0, *on, *vcol);
        }
        c.text(g, val, 214.0, y, 83.0, 14.0, 9.5, 2, 2, *vcol);
    }

    // Scrollbar (ui_frme.c)
    let thumb_h = ((active_row + 1) as f32 * 119.0) / 8.0;
    c.fill(g, 309.0, 30.0, 1.0, 119.0, lcd_col::TILE_EDGE);
    c.fill(g, 307.0, 30.0, 5.0, 1.0, lcd_col::TILE_EDGE);
    c.fill(g, 307.0, 148.0, 5.0, 1.0, lcd_col::TILE_EDGE);
    c.fill(g, 307.0, 30.0, 5.0, thumb_h, lcd_col::CYAN);

    c.pips(g, 8.0, 159.0, 3);
    c.text(g, "K1:NEXT  K2:EDIT  K1L:EXIT", 96.0, 153.0, 216.0, 14.0, 10.0, 1, 2, lcd_col::MUTED_GRAY);
}

#[cfg(test)]
mod lcd_tests {
    use super::*;

    #[test]
    fn lcd_format_matches_firmware() {
        assert_eq!(lcd_fmt_fixed_3(5_200), "5.200");
        assert_eq!(lcd_fmt_fixed_3(24_150), "24.150");
        assert_eq!(lcd_fmt_fixed_3(105_678), "105.67");
        assert_eq!(lcd_fmt_power_mw(5_200), "5.200");
        assert_eq!(lcd_fmt_power_mw(12_345), "12.34");
        assert_eq!(lcd_fmt_power_mw(125_580), "125.58");
        assert_eq!(lcd_fmt_power_mw(1_234_567), "1234.5");
        assert_eq!(lcd_fmt_energy(1_234, 12_345), "1.23Ah 12.3Wh");
        assert_eq!(lcd_fmt_temp_c(259), "25°C");
        assert_eq!(lcd_fmt_temp_c(-35), "-3°C");
        assert_eq!(lcd_fmt_resistance(0, true), "OPEN");
        assert_eq!(lcd_fmt_resistance(450, false), "450mΩ");
        assert_eq!(lcd_fmt_resistance(12_340, false), "12.34Ω");
        assert_eq!(lcd_fmt_resistance(123_450, false), "123.4Ω");
        assert_eq!(lcd_fmt_resistance(1_250_000, false), "1.2kΩ");
        assert_eq!(lcd_fmt_wave_val(12_345, 0, true), "12.34W");
        assert_eq!(lcd_fmt_wave_val(125_580, 0, false), "125.5");
        assert_eq!(lcd_fmt_wave_val(5_250, 1, true), "5.25A");
        assert_eq!(lcd_fmt_wave_val(24_150, 2, true), "24.15V");
        assert_eq!(lcd_fmt_wave_val(365, 3, true), "36.5°C");
        assert_eq!(lcd_fmt_uptime(3661), "01:01:01");
        assert_eq!(lcd_vp_pct(19_600, 10_000, 29_200), 50);
        assert_eq!(lcd_vp_pct(9_000, 10_000, 29_200), 0);
        assert_eq!(lcd_vp_pct(30_000, 10_000, 29_200), 100);
    }
}
