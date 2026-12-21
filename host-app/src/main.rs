#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod app;
mod gfx;
mod http;
mod ota;
mod protocol;
mod richtext;
mod serial;
mod ui;
mod updater;

use app::{Action, App, FieldId, WM_APP_EVENT};
use gfx::Gfx;
use std::cell::RefCell;
use std::path::PathBuf;
use windows::core::w;
use windows::Win32::Foundation::{HWND, LPARAM, LRESULT, RECT, WPARAM};
use windows::Win32::Graphics::Gdi::{InvalidateRect, ValidateRect};
use windows::Win32::System::LibraryLoader::GetModuleHandleW;
use windows::Win32::UI::HiDpi::{
    GetDpiForWindow, SetProcessDpiAwarenessContext, DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2,
};
use windows::Win32::UI::Input::KeyboardAndMouse::{GetKeyState, VK_CONTROL, VK_RETURN, VK_BACK, VK_ESCAPE};
use windows::Win32::UI::Shell::{DragAcceptFiles, DragFinish, DragQueryFileW, HDROP};
use windows::Win32::UI::WindowsAndMessaging::{
    CreateWindowExW, DefWindowProcW, DispatchMessageW, GetClientRect, GetMessageW, GetWindowRect,
    IsZoomed, KillTimer, LoadCursorW, LoadIconW, PostQuitMessage, RegisterClassW, SetTimer,
    ShowWindow, TranslateMessage, CW_USEDEFAULT, HTBOTTOM, HTBOTTOMLEFT, HTBOTTOMRIGHT, HTCAPTION,
    HTCLIENT, HTLEFT, HTRIGHT, HTTOP, HTTOPLEFT, HTTOPRIGHT, IDC_ARROW, MSG, NCCALCSIZE_PARAMS,
    SW_MAXIMIZE, SW_MINIMIZE, SW_RESTORE, SW_SHOW, WM_CHAR, WM_CLOSE, WM_DESTROY, WM_DPICHANGED,
    WM_DROPFILES, WM_GETMINMAXINFO, WM_KEYDOWN, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEMOVE,
    WM_MOUSEWHEEL, WM_NCCALCSIZE, WM_NCHITTEST, WM_PAINT, WM_SIZE, WM_TIMER, WNDCLASSW,
    WS_MAXIMIZEBOX, WS_MINIMIZEBOX, WS_OVERLAPPEDWINDOW, WS_THICKFRAME, MINMAXINFO,
    PostMessageW,
};

const TIMER_ANIM: usize = 1;

struct Host {
    app: App,
    gfx: Gfx,
    timer_on: bool,
}

thread_local! {
    static HOST: RefCell<Option<Host>> = const { RefCell::new(None) };
}

fn dpi_scale(hwnd: HWND) -> f32 {
    let dpi = unsafe { GetDpiForWindow(hwnd) };
    if dpi == 0 { 1.0 } else { dpi as f32 / 96.0 }
}

fn pt_dip(hwnd: HWND, lp: LPARAM) -> (f32, f32) {
    let x = (lp.0 & 0xFFFF) as i16 as f32;
    let y = ((lp.0 >> 16) & 0xFFFF) as i16 as f32;
    let s = dpi_scale(hwnd);
    (x / s, y / s)
}

fn sync_timer(hwnd: HWND, host: &mut Host) {
    let want = host.app.needs_animation();
    if want && !host.timer_on {
        unsafe { let _ = SetTimer(Some(hwnd), TIMER_ANIM, 16, None); }
        host.timer_on = true;
    } else if !want && host.timer_on {
        unsafe { let _ = KillTimer(Some(hwnd), TIMER_ANIM); }
        host.timer_on = false;
    }
}

fn request_paint(hwnd: HWND, host: &mut Host) {
    sync_timer(hwnd, host);
    unsafe { let _ = InvalidateRect(Some(hwnd), None, false); }
}

fn hit_test_key(app: &App, x: f32, y: f32) -> Option<(Action, u32)> {
    for h in app.hits.iter().rev() {
        if h.rect.contains(x, y) {
            return Some((h.action, h.key));
        }
    }
    None
}

fn update_bl_slider(app: &mut App, x: f32) {
    let r = app.bl_slider_rect;
    let frac = ((x - (r.x + 8.0)) / (r.w - 16.0).max(1.0)).clamp(0.0, 1.0);
    let pct = (frac * 100.0).round() as u8;
    if pct != app.cfg.backlight_pct {
        app.cfg.backlight_pct = pct;
        app.cfg_dirty = true;
    }
}

extern "system" fn wnd_proc(hwnd: HWND, msg: u32, wp: WPARAM, lp: LPARAM) -> LRESULT {
    match msg {
        WM_NCCALCSIZE => {
            if wp.0 != 0 {
                let ncc = unsafe { &mut *(lp.0 as *mut NCCALCSIZE_PARAMS) };
                if unsafe { IsZoomed(hwnd).as_bool() } {
                    ncc.rgrc[0].top += 7;
                    ncc.rgrc[0].left += 7;
                    ncc.rgrc[0].right -= 7;
                    ncc.rgrc[0].bottom -= 7;
                }
                return LRESULT(0);
            }
            LRESULT(0)
        }
        WM_NCHITTEST => {
            let sx = (lp.0 & 0xFFFF) as i16;
            let sy = ((lp.0 >> 16) & 0xFFFF) as i16;
            let mut wr = RECT::default();
            unsafe { let _ = GetWindowRect(hwnd, &mut wr); }
            let border = (6.0 * dpi_scale(hwnd)).round() as i32;
            let lx = sx as i32 - wr.left;
            let ly = sy as i32 - wr.top;
            let rw = wr.right - wr.left;
            let rh = wr.bottom - wr.top;
            if !unsafe { IsZoomed(hwnd).as_bool() } {
                let left = lx < border;
                let right = lx >= rw - border;
                let top = ly < border;
                let bottom = ly >= rh - border;
                if top && left { return LRESULT(HTTOPLEFT as isize); }
                if top && right { return LRESULT(HTTOPRIGHT as isize); }
                if bottom && left { return LRESULT(HTBOTTOMLEFT as isize); }
                if bottom && right { return LRESULT(HTBOTTOMRIGHT as isize); }
                if left { return LRESULT(HTLEFT as isize); }
                if right { return LRESULT(HTRIGHT as isize); }
                if top { return LRESULT(HTTOP as isize); }
                if bottom { return LRESULT(HTBOTTOM as isize); }
            }
            let s = dpi_scale(hwnd);
            let dip_x = lx as f32 / s;
            let dip_y = ly as f32 / s;
            if dip_y < 44.0 {
                let over_interactive = HOST.with(|c| {
                    c.try_borrow()
                        .ok()
                        .and_then(|g| g.as_ref().map(|h| hit_test_key(&h.app, dip_x, dip_y).is_some()))
                        .unwrap_or(false)
                });
                if !over_interactive {
                    return LRESULT(HTCAPTION as isize);
                }
            }
            LRESULT(HTCLIENT as isize)
        }
        WM_GETMINMAXINFO => {
            let mm = unsafe { &mut *(lp.0 as *mut MINMAXINFO) };
            let s = dpi_scale(hwnd);
            mm.ptMinTrackSize.x = (1120.0 * s) as i32;
            mm.ptMinTrackSize.y = (700.0 * s) as i32;
            LRESULT(0)
        }
        WM_SIZE => {
            let pw = (lp.0 & 0xFFFF) as u32;
            let ph = ((lp.0 >> 16) & 0xFFFF) as u32;
            if pw == 0 || ph == 0 {
                return LRESULT(0);
            }
            let dpi = unsafe { GetDpiForWindow(hwnd) } as f32;
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.gfx.resize(pw, ph, dpi);
                    request_paint(hwnd, h);
                }
            });
            LRESULT(0)
        }
        WM_DPICHANGED => {
            let dpi = (wp.0 & 0xFFFF) as f32;
            let mut rc = RECT::default();
            unsafe { let _ = GetClientRect(hwnd, &mut rc); }
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.gfx.resize((rc.right - rc.left).max(1) as u32, (rc.bottom - rc.top).max(1) as u32, dpi);
                    request_paint(hwnd, h);
                }
            });
            LRESULT(0)
        }
        WM_APP_EVENT => {
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.app.drain_events();
                    request_paint(hwnd, h);
                }
            });
            LRESULT(0)
        }
        WM_TIMER => {
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    let keep = h.app.step_animations();
                    if !keep && !h.app.needs_animation() && h.timer_on {
                        unsafe { let _ = KillTimer(Some(hwnd), TIMER_ANIM); }
                        h.timer_on = false;
                    }
                    unsafe { let _ = InvalidateRect(Some(hwnd), None, false); }
                }
            });
            LRESULT(0)
        }
        WM_MOUSEMOVE => {
            let (x, y) = pt_dip(hwnd, lp);
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.app.cursor_x = x;
                    h.app.cursor_y = y;
                    if h.app.dragging_bl {
                        update_bl_slider(&mut h.app, x);
                    }
                    if h.app.hist_dragging && !h.app.hist_records.is_empty() {
                        let dx = x - h.app.hist_drag_x;
                        let total = h.app.hist_records.len() as f32;
                        let vis = total / h.app.hist_zoom.max(1.0);
                        let delta = -dx / h.app.hist_rect.w.max(1.0) * vis;
                        h.app.hist_pan = (h.app.hist_drag_pan0 + delta).clamp(0.0, (total - vis).max(0.0));
                    }
                    let new_hov = hit_test_key(&h.app, x, y).map(|(_, k)| k).unwrap_or(0);
                    let need_hover = new_hov != h.app.hover_key
                        || h.app.scope_rect.contains(x, y)
                        || h.app.hist_rect.contains(x, y)
                        || h.app.dragging_bl
                        || h.app.hist_dragging;
                    h.app.hover_key = new_hov;
                    if need_hover {
                        request_paint(hwnd, h);
                    }
                }
            });
            LRESULT(0)
        }
        WM_LBUTTONDOWN => {
            let (x, y) = pt_dip(hwnd, lp);
            let mut deferred_win: Option<Action> = None;
            let mut deferred_dwm_dark: Option<bool> = None;
            let mut deferred_url: Option<String> = None;
            let mut deferred_save: Option<(&'static str, &'static str, &'static str, String)> = None;
            let mut deferred_pick = false;
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    if h.app.view == app::ViewId::Config && h.app.bl_slider_rect.contains(x, y) {
                        h.app.dragging_bl = true;
                        update_bl_slider(&mut h.app, x);
                        request_paint(hwnd, h);
                        return;
                    }
                    if h.app.view == app::ViewId::Logs && h.app.hist_rect.contains(x, y) && h.app.hist_zoom > 1.0 {
                        h.app.hist_dragging = true;
                        h.app.hist_drag_x = x;
                        h.app.hist_drag_pan0 = h.app.hist_pan;
                    }
                    if let Some((act, key)) = hit_test_key(&h.app, x, y) {
                        h.app.pressed_key = key;
                        if !matches!(act, Action::FocusField(_)) {
                            h.app.active_field = None;
                        }
                        if !matches!(act, Action::PortDropdown | Action::SelectPort(_)) && h.app.port_menu_open {
                            h.app.port_menu_open = false;
                            h.app.port_menu_spring.target = 0.0;
                        }
                        match act {
                            Action::WinMin | Action::WinMax | Action::WinClose => {
                                h.app.pressed_key = 0;
                                deferred_win = Some(act);
                            }
                            Action::ToggleTheme => {
                                h.app.handle_action(act);
                                deferred_dwm_dark = Some(h.app.dark);
                            }
                            Action::FwNotes | Action::AppNotes => {
                                h.app.pressed_key = 0;
                                deferred_url = h.app.notes_url(act);
                            }
                            Action::OtaPick => {
                                h.app.pressed_key = 0;
                                deferred_pick = true;
                            }
                            Action::ExportLiveCsv | Action::LogExportCsv | Action::LogExportJson => {
                                h.app.pressed_key = 0;
                                deferred_save = h.app.prepare_export(act);
                            }
                            _ => h.app.handle_action(act),
                        }
                    } else {
                        h.app.active_field = None;
                        if h.app.port_menu_open {
                            h.app.port_menu_open = false;
                            h.app.port_menu_spring.target = 0.0;
                        }
                    }
                    request_paint(hwnd, h);
                }
            });
            // Run window state changes, DWM calls, shell opens, and modal dialogs strictly outside
            // HOST.borrow_mut(), because Windows synchronously dispatches WM_SIZE / WM_PAINT /
            // WM_TIMER / COM/DDE messages re-entrantly into wnd_proc.
            if let Some(act) = deferred_win {
                match act {
                    Action::WinMin => unsafe {
                        let _ = ShowWindow(hwnd, SW_MINIMIZE);
                    },
                    Action::WinMax => unsafe {
                        let zoomed = IsZoomed(hwnd).as_bool();
                        let _ = ShowWindow(hwnd, if zoomed { SW_RESTORE } else { SW_MAXIMIZE });
                    },
                    Action::WinClose => unsafe {
                        let _ = PostMessageW(Some(hwnd), WM_CLOSE, WPARAM(0), LPARAM(0));
                    },
                    _ => {}
                }
            } else if let Some(dark) = deferred_dwm_dark {
                app::apply_dwm_chrome_hwnd(hwnd, dark);
            } else if let Some(url) = deferred_url {
                if let Err(e) = app::open_url(&url) {
                    HOST.with(|c| {
                        if let Some(h) = c.borrow_mut().as_mut() {
                            h.app.push_toast(e, 2);
                            request_paint(hwnd, h);
                        }
                    });
                }
            } else if deferred_pick {
                if let Some(path) = app::pick_firmware_dialog(hwnd) {
                    HOST.with(|c| {
                        if let Some(h) = c.borrow_mut().as_mut() {
                            h.app.load_firmware_path(path);
                            request_paint(hwnd, h);
                        }
                    });
                }
            } else if let Some((default_name, label, ext, content)) = deferred_save {
                if let Some(path) = app::save_file_dialog(hwnd, default_name, label, ext) {
                    let res = std::fs::write(&path, content);
                    HOST.with(|c| {
                        if let Some(h) = c.borrow_mut().as_mut() {
                            match res {
                                Ok(()) => h.app.push_toast(format!("已导出 {label}"), 1),
                                Err(e) => h.app.push_toast(format!("导出失败: {e}"), 2),
                            }
                            request_paint(hwnd, h);
                        }
                    });
                }
            }
            LRESULT(0)
        }
        WM_LBUTTONUP => {
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.app.pressed_key = 0;
                    h.app.dragging_bl = false;
                    h.app.hist_dragging = false;
                    request_paint(hwnd, h);
                }
            });
            LRESULT(0)
        }
        WM_MOUSEWHEEL => {
            let delta = ((wp.0 >> 16) as i16) as f32 / 120.0;
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    if h.app.view == app::ViewId::Logs {
                        if h.app.hist_rect.contains(h.app.cursor_x, h.app.cursor_y) && !h.app.hist_records.is_empty() {
                            h.app.hist_zoom = (h.app.hist_zoom * if delta > 0.0 { 1.25 } else { 0.8 }).clamp(1.0, 40.0);
                        } else {
                            h.app.log_scroll = (h.app.log_scroll - delta * 48.0).max(0.0);
                        }
                        request_paint(hwnd, h);
                    } else if h.app.view == app::ViewId::Ota {
                        if h.app.ota_pane == 0 && h.app.fw_notes_rect.contains(h.app.cursor_x, h.app.cursor_y) {
                            let max_s = (h.app.fw_notes_content_h - h.app.fw_notes_rect.h).max(0.0);
                            h.app.fw_notes_scroll = (h.app.fw_notes_scroll - delta * 36.0).clamp(0.0, max_s);
                            request_paint(hwnd, h);
                        } else if h.app.ota_pane == 1 && h.app.host_notes_rect.contains(h.app.cursor_x, h.app.cursor_y) {
                            let max_s = (h.app.host_notes_content_h - h.app.host_notes_rect.h).max(0.0);
                            h.app.host_notes_scroll = (h.app.host_notes_scroll - delta * 36.0).clamp(0.0, max_s);
                            request_paint(hwnd, h);
                        }
                    }
                }
            });
            LRESULT(0)
        }
        WM_KEYDOWN => {
            let vk = wp.0 as i32;
            let ctrl = unsafe { GetKeyState(VK_CONTROL.0 as i32) } < 0;
            // Read clipboard before borrowing HOST so OpenClipboard cannot re-enter mid-borrow.
            let clip_text = if ctrl && vk == 'V' as i32 {
                app::read_clipboard_text(hwnd)
            } else {
                None
            };
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    if vk == VK_ESCAPE.0 as i32 {
                        h.app.active_field = None;
                        h.app.modal_clear = false;
                        h.app.modal_spring.target = 0.0;
                        h.app.connect_modal = false;
                        h.app.connect_modal_spring.target = 0.0;
                        h.app.port_menu_open = false;
                        h.app.port_menu_spring.target = 0.0;
                        request_paint(hwnd, h);
                        return;
                    }
                    if let Some(fid) = h.app.active_field {
                        if ctrl && vk == 'V' as i32 {
                            if let Some(ref clip) = clip_text {
                                h.app.field_mut(fid).push_str(clip.trim());
                                mark_field_dirty(&mut h.app, fid);
                            }
                        } else if vk == VK_BACK.0 as i32 {
                            h.app.field_mut(fid).pop();
                            mark_field_dirty(&mut h.app, fid);
                        } else if vk == VK_RETURN.0 as i32 {
                            h.app.active_field = None;
                            if fid == FieldId::ManualHex {
                                h.app.handle_action(Action::ManualSend);
                            }
                        }
                        request_paint(hwnd, h);
                    }
                }
            });
            LRESULT(0)
        }
        WM_CHAR => {
            let ch_u = wp.0 as u32;
            if ch_u >= 32 {
                if let Some(ch) = char::from_u32(ch_u) {
                    HOST.with(|c| {
                        if let Some(h) = c.borrow_mut().as_mut() {
                            if let Some(fid) = h.app.active_field {
                                h.app.field_mut(fid).push(ch);
                                mark_field_dirty(&mut h.app, fid);
                                request_paint(hwnd, h);
                            }
                        }
                    });
                }
            }
            LRESULT(0)
        }
        WM_DROPFILES => {
            let hdrop = HDROP(wp.0 as *mut _);
            let mut buf = [0u16; 512];
            let len = unsafe { DragQueryFileW(hdrop, 0, Some(&mut buf)) };
            unsafe { DragFinish(hdrop); }
            if len > 0 {
                let path = PathBuf::from(String::from_utf16_lossy(&buf[..len as usize]));
                HOST.with(|c| {
                    if let Some(h) = c.borrow_mut().as_mut() {
                        h.app.handle_action(Action::Nav(app::ViewId::Ota));
                        h.app.handle_action(Action::OtaPane(0));
                        h.app.load_firmware_path(path);
                        request_paint(hwnd, h);
                    }
                });
            }
            LRESULT(0)
        }
        WM_PAINT => {
            let dpi = unsafe { GetDpiForWindow(hwnd) } as f32;
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    if h.gfx.ensure_rt(hwnd, dpi) {
                        ui::render(&mut h.app, &mut h.gfx);
                    }
                }
            });
            unsafe { let _ = ValidateRect(Some(hwnd), None); }
            LRESULT(0)
        }
        WM_CLOSE => {
            HOST.with(|c| {
                if let Some(h) = c.borrow_mut().as_mut() {
                    h.app.serial.disconnect();
                }
            });
            unsafe { let _ = windows::Win32::UI::WindowsAndMessaging::DestroyWindow(hwnd); }
            LRESULT(0)
        }
        WM_DESTROY => {
            unsafe { PostQuitMessage(0); }
            LRESULT(0)
        }
        _ => unsafe { DefWindowProcW(hwnd, msg, wp, lp) },
    }
}

fn mark_field_dirty(app: &mut App, fid: FieldId) {
    if matches!(
        fid,
        FieldId::CfgShunt
            | FieldId::CfgVg
            | FieldId::CfgVo
            | FieldId::CfgIg
            | FieldId::CfgIo
            | FieldId::CfgOvp
            | FieldId::CfgOcp
            | FieldId::CfgOtp
            | FieldId::CfgVpMin
            | FieldId::CfgVpMax
    ) {
        app.cfg_dirty = true;
    }
}

fn main() {
    updater::cleanup_old_exe();
    let settings = updater::load_settings();
    let hardware_render = settings.hardware_render;

    unsafe {
        let _ = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        let hinst = GetModuleHandleW(None).unwrap();
        let icon = LoadIconW(Some(hinst.into()), PCWSTR_RES(1)).ok();
        let cursor = LoadCursorW(None, IDC_ARROW).ok();
        let wc = WNDCLASSW {
            lpfnWndProc: Some(wnd_proc),
            hInstance: hinst.into(),
            hIcon: icon.unwrap_or_default(),
            hCursor: cursor.unwrap_or_default(),
            lpszClassName: w!("FFPowerMeterNativeWnd"),
            ..Default::default()
        };
        RegisterClassW(&wc);

        let sys_dpi = windows::Win32::UI::HiDpi::GetDpiForSystem().max(96) as f32;
        let win_w = (1400.0 * sys_dpi / 96.0).round() as i32;
        let win_h = (860.0 * sys_dpi / 96.0).round() as i32;
        let hwnd = CreateWindowExW(
            Default::default(),
            w!("FFPowerMeterNativeWnd"),
            w!("FF-PowerMeter"),
            WS_OVERLAPPEDWINDOW | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
            CW_USEDEFAULT,
            CW_USEDEFAULT,
            win_w,
            win_h,
            None,
            None,
            Some(hinst.into()),
            None,
        )
        .unwrap();
        DragAcceptFiles(hwnd, true);

        let gfx = Gfx::new(hardware_render).expect("Direct2D init failed");
        let app = App::new(hwnd, settings);
        HOST.with(|c| {
            *c.borrow_mut() = Some(Host {
                app,
                gfx,
                timer_on: false,
            });
        });

        let _ = ShowWindow(hwnd, SW_SHOW);
        HOST.with(|c| {
            if let Some(h) = c.borrow_mut().as_mut() {
                sync_timer(hwnd, h);
            }
        });
        let mut msg = MSG::default();
        while GetMessageW(&mut msg, None, 0, 0).as_bool() {
            let _ = TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

#[allow(non_snake_case)]
fn PCWSTR_RES(id: u16) -> windows::core::PCWSTR {
    windows::core::PCWSTR(id as usize as *const u16)
}
