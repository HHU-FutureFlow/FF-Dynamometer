use std::collections::HashMap;
use windows::core::{w, Interface, PCWSTR};
use windows::Win32::Foundation::{HWND, RECT};
use windows::Win32::Graphics::Direct2D::Common::{
    D2D1_ALPHA_MODE_IGNORE, D2D1_BEZIER_SEGMENT, D2D1_COLOR_F, D2D1_FIGURE_BEGIN_FILLED,
    D2D1_FIGURE_BEGIN_HOLLOW, D2D1_FIGURE_END_CLOSED, D2D1_FIGURE_END_OPEN, D2D1_GRADIENT_STOP,
    D2D1_PIXEL_FORMAT, D2D_RECT_F, D2D_SIZE_U,
};
use windows::Win32::Graphics::Direct2D::{
    D2D1CreateFactory, ID2D1Bitmap, ID2D1DCRenderTarget, ID2D1Factory, ID2D1HwndRenderTarget,
    ID2D1LinearGradientBrush, ID2D1RenderTarget, ID2D1SolidColorBrush, ID2D1StrokeStyle,
    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
    D2D1_BITMAP_PROPERTIES, D2D1_BRUSH_PROPERTIES, D2D1_CAP_STYLE_ROUND,
    D2D1_DRAW_TEXT_OPTIONS_CLIP, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT, D2D1_ELLIPSE,
    D2D1_EXTEND_MODE_CLAMP, D2D1_FACTORY_TYPE_SINGLE_THREADED, D2D1_GAMMA_2_2,
    D2D1_HWND_RENDER_TARGET_PROPERTIES, D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES,
    D2D1_LINE_JOIN_ROUND, D2D1_PRESENT_OPTIONS_NONE, D2D1_RENDER_TARGET_PROPERTIES,
    D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1_ROUNDED_RECT,
    D2D1_STROKE_STYLE_PROPERTIES, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE,
};
use windows::Win32::Graphics::DirectWrite::{
    DWriteCreateFactory, IDWriteFactory, IDWriteTextFormat, DWRITE_FACTORY_TYPE_SHARED,
    DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_ITALIC, DWRITE_FONT_STYLE_NORMAL,
    DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_WEIGHT_NORMAL,
    DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_MEASURING_MODE_NATURAL,
    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
    DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_TEXT_ALIGNMENT_LEADING,
    DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_TEXT_METRICS, DWRITE_TEXT_RANGE,
    DWRITE_WORD_WRAPPING_NO_WRAP, DWRITE_WORD_WRAPPING_WRAP,
};
use windows::Win32::Graphics::Dxgi::Common::DXGI_FORMAT_B8G8R8A8_UNORM;
use windows::Win32::Graphics::Gdi::{
    CreateCompatibleDC, CreateDIBSection, DeleteDC, DeleteObject, SelectObject, BITMAPINFO,
    BITMAPINFOHEADER, BI_RGB, DIB_RGB_COLORS,
};
use windows::Win32::UI::WindowsAndMessaging::GetClientRect;
use windows_numerics::{Matrix3x2, Vector2};

#[derive(Clone, Copy, Debug)]
pub struct Rgba(pub f32, pub f32, pub f32, pub f32);

impl Rgba {
    pub const fn hex(rgb: u32, a: f32) -> Self {
        Self(
            ((rgb >> 16) & 0xFF) as f32 / 255.0,
            ((rgb >> 8) & 0xFF) as f32 / 255.0,
            (rgb & 0xFF) as f32 / 255.0,
            a,
        )
    }

    pub fn with_a(self, a: f32) -> Self {
        Self(self.0, self.1, self.2, a)
    }

    pub fn lerp(self, other: Self, t: f32) -> Self {
        let t = t.clamp(0.0, 1.0);
        Self(
            self.0 + (other.0 - self.0) * t,
            self.1 + (other.1 - self.1) * t,
            self.2 + (other.2 - self.2) * t,
            self.3 + (other.3 - self.3) * t,
        )
    }

    pub fn to_d2d(self) -> D2D1_COLOR_F {
        D2D1_COLOR_F {
            r: self.0,
            g: self.1,
            b: self.2,
            a: self.3,
        }
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct Rect {
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
}

impl Rect {
    pub const fn new(x: f32, y: f32, w: f32, h: f32) -> Self {
        Self { x, y, w, h }
    }

    pub fn contains(&self, px: f32, py: f32) -> bool {
        px >= self.x && px <= self.x + self.w && py >= self.y && py <= self.y + self.h
    }

    pub fn inset(&self, d: f32) -> Self {
        Self {
            x: self.x + d,
            y: self.y + d,
            w: (self.w - d * 2.0).max(0.0),
            h: (self.h - d * 2.0).max(0.0),
        }
    }

    pub fn to_d2d(&self) -> D2D_RECT_F {
        D2D_RECT_F {
            left: self.x,
            top: self.y,
            right: self.x + self.w,
            bottom: self.y + self.h,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct Spring {
    pub value: f32,
    pub vel: f32,
    pub target: f32,
    pub stiffness: f32,
    pub damping: f32,
}

impl Spring {
    pub const fn new(initial: f32, stiffness: f32, damping: f32) -> Self {
        Self {
            value: initial,
            vel: 0.0,
            target: initial,
            stiffness,
            damping,
        }
    }

    pub fn snap(&mut self, v: f32) {
        self.value = v;
        self.target = v;
        self.vel = 0.0;
    }

    pub fn step(&mut self, dt: f32) -> bool {
        let dt = dt.clamp(0.001, 0.05);
        let force = (self.target - self.value) * self.stiffness;
        self.vel = (self.vel + force * dt) * (-self.damping * dt).exp();
        self.value += self.vel * dt;
        if (self.target - self.value).abs() < 0.0015 && self.vel.abs() < 0.004 {
            self.value = self.target;
            self.vel = 0.0;
            false
        } else {
            true
        }
    }

    pub fn active(&self) -> bool {
        (self.target - self.value).abs() >= 0.0015 || self.vel.abs() >= 0.004
    }
}

#[derive(Clone, Copy)]
pub struct Theme {
    pub dark: bool,
    pub bg_app: Rgba,
    pub bg_chrome: Rgba,
    pub bg_sidebar: Rgba,
    pub bg_surface: Rgba,
    pub bg_surface_2: Rgba,
    pub bg_hover: Rgba,
    pub bg_canvas: Rgba,
    pub bg_log: Rgba,
    pub border: Rgba,
    pub border_strong: Rgba,
    pub shadow: Rgba,
    pub text: Rgba,
    pub text_muted: Rgba,
    pub text_dim: Rgba,
    pub accent: Rgba,
    pub accent_hover: Rgba,
    pub accent_soft: Rgba,
    pub u: Rgba,
    pub u_soft: Rgba,
    pub i: Rgba,
    pub i_soft: Rgba,
    pub p: Rgba,
    pub p_soft: Rgba,
    pub t: Rgba,
    pub ok: Rgba,
    pub ok_bg: Rgba,
    pub warn: Rgba,
    pub warn_bg: Rgba,
    pub err: Rgba,
    pub err_bg: Rgba,
    pub grid: Rgba,
}

impl Theme {
    pub const fn dark() -> Self {
        Self {
            dark: true,
            bg_app: Rgba::hex(0x0D0F13, 1.0),
            bg_chrome: Rgba::hex(0x111419, 1.0),
            bg_sidebar: Rgba::hex(0x111419, 1.0),
            bg_surface: Rgba::hex(0x161A21, 1.0),
            bg_surface_2: Rgba::hex(0x1C212A, 1.0),
            bg_hover: Rgba::hex(0x242B37, 1.0),
            bg_canvas: Rgba::hex(0x101318, 1.0),
            bg_log: Rgba::hex(0x0F1216, 1.0),
            border: Rgba(1.0, 1.0, 1.0, 0.075),
            border_strong: Rgba(1.0, 1.0, 1.0, 0.14),
            shadow: Rgba(0.0, 0.0, 0.0, 0.42),
            text: Rgba::hex(0xEDF0F5, 1.0),
            text_muted: Rgba::hex(0x98A2B3, 1.0),
            text_dim: Rgba::hex(0x6C7686, 1.0),
            accent: Rgba::hex(0x4F8FF9, 1.0),
            accent_hover: Rgba::hex(0x69A1FB, 1.0),
            accent_soft: Rgba::hex(0x4F8FF9, 0.16),
            u: Rgba::hex(0xF0B24A, 1.0),
            u_soft: Rgba::hex(0xF0B24A, 0.16),
            i: Rgba::hex(0x34D399, 1.0),
            i_soft: Rgba::hex(0x34D399, 0.15),
            p: Rgba::hex(0x60A5FA, 1.0),
            p_soft: Rgba::hex(0x60A5FA, 0.16),
            t: Rgba::hex(0xFB7185, 1.0),
            ok: Rgba::hex(0x34D399, 1.0),
            ok_bg: Rgba::hex(0x34D399, 0.15),
            warn: Rgba::hex(0xFBBF24, 1.0),
            warn_bg: Rgba::hex(0xFBBF24, 0.15),
            err: Rgba::hex(0xF87171, 1.0),
            err_bg: Rgba::hex(0xF87171, 0.15),
            grid: Rgba(1.0, 1.0, 1.0, 0.06),
        }
    }

    pub const fn light() -> Self {
        Self {
            dark: false,
            bg_app: Rgba::hex(0xEEF1F5, 1.0),
            bg_chrome: Rgba::hex(0xF6F8FA, 1.0),
            bg_sidebar: Rgba::hex(0xF8F9FB, 1.0),
            bg_surface: Rgba::hex(0xFFFFFF, 1.0),
            bg_surface_2: Rgba::hex(0xF2F4F8, 1.0),
            bg_hover: Rgba::hex(0xE8ECF2, 1.0),
            bg_canvas: Rgba::hex(0xFAFBFD, 1.0),
            bg_log: Rgba::hex(0xF5F7FA, 1.0),
            border: Rgba(0.06, 0.09, 0.16, 0.085),
            border_strong: Rgba(0.06, 0.09, 0.16, 0.16),
            shadow: Rgba(0.06, 0.09, 0.16, 0.09),
            text: Rgba::hex(0x12161D, 1.0),
            text_muted: Rgba::hex(0x4A5565, 1.0),
            text_dim: Rgba::hex(0x6B7585, 1.0),
            accent: Rgba::hex(0x2563EB, 1.0),
            accent_hover: Rgba::hex(0x1D4ED8, 1.0),
            accent_soft: Rgba::hex(0x2563EB, 0.11),
            u: Rgba::hex(0xB46900, 1.0),
            u_soft: Rgba::hex(0xB46900, 0.12),
            i: Rgba::hex(0x0A7C49, 1.0),
            i_soft: Rgba::hex(0x0A7C49, 0.12),
            p: Rgba::hex(0x1D5FD0, 1.0),
            p_soft: Rgba::hex(0x1D5FD0, 0.12),
            t: Rgba::hex(0xBE2F43, 1.0),
            ok: Rgba::hex(0x0A7C49, 1.0),
            ok_bg: Rgba::hex(0xE5F6ED, 1.0),
            warn: Rgba::hex(0x9A5D00, 1.0),
            warn_bg: Rgba::hex(0xFEF3DC, 1.0),
            err: Rgba::hex(0xB82C2C, 1.0),
            err_bg: Rgba::hex(0xFDEAEA, 1.0),
            grid: Rgba(0.06, 0.09, 0.16, 0.07),
        }
    }
}

#[derive(Clone, Copy, Hash, PartialEq, Eq)]
pub struct FontKey {
    pub kind: u8, // 0=sans, 1=mono
    pub size_q: u16, // size * 2
    pub weight: u8,  // 0=normal, 1=medium, 2=semibold, 3=bold
    pub align: u8,   // 0=left, 1=center, 2=right
    pub valign: u8,  // 0=center, 1=top
    pub wrap: bool,
}

#[derive(Clone, Copy)]
pub enum Icon {
    Activity,
    History,
    Sliders,
    Upload,
    Terminal,
    Refresh,
    Sun,
    Min,
    Max,
    Close,
    Bolt,
    Chevron,
}

pub struct Gfx {
    d2d: ID2D1Factory,
    dwrite: IDWriteFactory,
    hwnd_rt: Option<ID2D1HwndRenderTarget>,
    pub rt: Option<ID2D1RenderTarget>,
    brush: Option<ID2D1SolidColorBrush>,
    rich_brushes: [Option<ID2D1SolidColorBrush>; 4],
    round_stroke: Option<ID2D1StrokeStyle>,
    formats: HashMap<FontKey, IDWriteTextFormat>,
    blur_cache: Option<(u64, ID2D1Bitmap)>,
    pub hardware: bool,
    pub dpi: f32,
    pub width: f32,
    pub height: f32,
    pub pixel_w: u32,
    pub pixel_h: u32,
}

impl Gfx {
    pub fn new(hardware: bool) -> Result<Self, String> {
        let d2d: ID2D1Factory =
            unsafe { D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, None) }
                .map_err(|e| format!("D2D1 init failed: {e}"))?;
        let dwrite: IDWriteFactory =
            unsafe { DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED) }
                .map_err(|e| format!("DWrite init failed: {e}"))?;
        let round_stroke = unsafe {
            let props = D2D1_STROKE_STYLE_PROPERTIES {
                startCap: D2D1_CAP_STYLE_ROUND,
                endCap: D2D1_CAP_STYLE_ROUND,
                lineJoin: D2D1_LINE_JOIN_ROUND,
                ..Default::default()
            };
            d2d.CreateStrokeStyle(&props, None).ok()
        };
        Ok(Self {
            d2d,
            dwrite,
            hwnd_rt: None,
            rt: None,
            brush: None,
            rich_brushes: [None, None, None, None],
            round_stroke,
            formats: HashMap::new(),
            blur_cache: None,
            hardware,
            dpi: 96.0,
            width: 1380.0,
            height: 840.0,
            pixel_w: 1380,
            pixel_h: 840,
        })
    }

    pub fn ensure_rt(&mut self, hwnd: HWND, dpi: f32) -> bool {
        self.dpi = dpi.max(72.0);
        let mut rc = RECT::default();
        unsafe {
            let _ = GetClientRect(hwnd, &mut rc);
        }
        let pw = (rc.right - rc.left).max(1) as u32;
        let ph = (rc.bottom - rc.top).max(1) as u32;
        let scale = self.dpi / 96.0;
        self.pixel_w = pw;
        self.pixel_h = ph;
        self.width = pw as f32 / scale;
        self.height = ph as f32 / scale;

        if let Some(rt) = &self.hwnd_rt {
            unsafe {
                rt.SetDpi(self.dpi, self.dpi);
            }
            return true;
        }
        let rt_type = if self.hardware {
            D2D1_RENDER_TARGET_TYPE_DEFAULT
        } else {
            D2D1_RENDER_TARGET_TYPE_SOFTWARE
        };
        let props = D2D1_RENDER_TARGET_PROPERTIES {
            r#type: rt_type,
            pixelFormat: D2D1_PIXEL_FORMAT {
                format: DXGI_FORMAT_B8G8R8A8_UNORM,
                alphaMode: D2D1_ALPHA_MODE_IGNORE,
            },
            dpiX: self.dpi,
            dpiY: self.dpi,
            ..Default::default()
        };
        let hprops = D2D1_HWND_RENDER_TARGET_PROPERTIES {
            hwnd,
            pixelSize: D2D_SIZE_U {
                width: pw,
                height: ph,
            },
            presentOptions: D2D1_PRESENT_OPTIONS_NONE,
        };
        if let Ok(rt) = unsafe { self.d2d.CreateHwndRenderTarget(&props, &hprops) } {
            unsafe {
                rt.SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                rt.SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
            }
            let base: ID2D1RenderTarget = rt.cast().unwrap();
            self.brush = unsafe { base.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok();
            self.rich_brushes = [
                unsafe { base.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok(),
                unsafe { base.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok(),
                unsafe { base.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok(),
                unsafe { base.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok(),
            ];
            self.hwnd_rt = Some(rt);
            self.rt = Some(base);
            self.blur_cache = None;
            true
        } else {
            false
        }
    }

    pub fn resize(&mut self, pw: u32, ph: u32, dpi: f32) {
        self.dpi = dpi.max(72.0);
        let scale = self.dpi / 96.0;
        self.pixel_w = pw.max(1);
        self.pixel_h = ph.max(1);
        self.width = self.pixel_w as f32 / scale;
        self.height = self.pixel_h as f32 / scale;
        self.blur_cache = None;
        if let Some(rt) = &self.hwnd_rt {
            unsafe {
                rt.SetDpi(self.dpi, self.dpi);
                let _ = rt.Resize(&D2D_SIZE_U {
                    width: self.pixel_w,
                    height: self.pixel_h,
                });
            }
        }
    }

    pub fn clear_blur_cache(&mut self) {
        self.blur_cache = None;
    }

    pub fn ensure_frosted_bg<F>(&mut self, cache_key: u64, draw_scene: F)
    where
        F: FnOnce(&mut Self),
    {
        if self.blur_cache.as_ref().is_none_or(|(k, _)| *k != cache_key) {
            self.build_blur_cache(cache_key, draw_scene);
        }
    }

    pub fn draw_frosted_cached(&self, alpha: f32) {
        if let (Some(rt), Some((_, bmp))) = (&self.rt, &self.blur_cache) {
            let dest = Rect::new(0.0, 0.0, self.width, self.height).to_d2d();
            unsafe {
                rt.DrawBitmap(
                    bmp,
                    Some(&dest),
                    alpha.clamp(0.0, 1.0),
                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR,
                    None,
                );
            }
        }
    }

    fn build_blur_cache<F>(&mut self, cache_key: u64, draw_scene: F)
    where
        F: FnOnce(&mut Self),
    {
        let pw = self.pixel_w.max(8);
        let ph = self.pixel_h.max(8);
        let (dc, bmp_gdi, bits) = unsafe {
            let dc = CreateCompatibleDC(None);
            let bi = BITMAPINFO {
                bmiHeader: BITMAPINFOHEADER {
                    biSize: std::mem::size_of::<BITMAPINFOHEADER>() as u32,
                    biWidth: pw as i32,
                    biHeight: -(ph as i32), // top-down
                    biPlanes: 1,
                    biBitCount: 32,
                    biCompression: BI_RGB.0,
                    ..Default::default()
                },
                ..Default::default()
            };
            let mut ptr: *mut std::ffi::c_void = std::ptr::null_mut();
            let hbmp = CreateDIBSection(Some(dc), &bi, DIB_RGB_COLORS, &mut ptr, None, 0);
            let Ok(hbmp) = hbmp else {
                let _ = DeleteDC(dc);
                return;
            };
            let old = SelectObject(dc, hbmp.into());
            (dc, (hbmp, old), ptr as *mut u8)
        };
        if bits.is_null() {
            unsafe {
                let _ = SelectObject(dc, bmp_gdi.1);
                let _ = DeleteObject(bmp_gdi.0.into());
                let _ = DeleteDC(dc);
            }
            return;
        }

        let props = D2D1_RENDER_TARGET_PROPERTIES {
            r#type: D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            pixelFormat: D2D1_PIXEL_FORMAT {
                format: DXGI_FORMAT_B8G8R8A8_UNORM,
                alphaMode: D2D1_ALPHA_MODE_IGNORE,
            },
            dpiX: self.dpi,
            dpiY: self.dpi,
            ..Default::default()
        };
        let dc_rt: Option<ID2D1DCRenderTarget> = unsafe { self.d2d.CreateDCRenderTarget(&props).ok() };
        let Some(dc_rt) = dc_rt else {
            unsafe {
                let _ = SelectObject(dc, bmp_gdi.1);
                let _ = DeleteObject(bmp_gdi.0.into());
                let _ = DeleteDC(dc);
            }
            return;
        };
        let bind_rc = RECT { left: 0, top: 0, right: pw as i32, bottom: ph as i32 };
        if unsafe { dc_rt.BindDC(dc, &bind_rc).is_err() } {
            unsafe {
                let _ = SelectObject(dc, bmp_gdi.1);
                let _ = DeleteObject(bmp_gdi.0.into());
                let _ = DeleteDC(dc);
            }
            return;
        }

        let saved_rt = self.rt.take();
        let saved_brush = self.brush.take();
        let base_dc: ID2D1RenderTarget = dc_rt.cast().unwrap();
        unsafe {
            base_dc.SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            base_dc.SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);
        }
        self.brush = unsafe { base_dc.CreateSolidColorBrush(&Rgba::hex(0xFFFFFF, 1.0).to_d2d(), None) }.ok();
        self.rt = Some(base_dc);
        draw_scene(self);
        if let Some(rt) = &self.rt {
            unsafe {
                let _ = rt.EndDraw(None, None);
            }
        }
        self.rt = saved_rt;
        self.brush = saved_brush;

        // Downsample 1/8 + 3-pass separable box blur (smooth Gaussian frosted glass)
        let div = 8usize;
        let sw = (pw as usize / div).max(4);
        let sh = (ph as usize / div).max(4);
        let mut small = vec![0u8; sw * sh * 4];
        unsafe {
            let src = std::slice::from_raw_parts(bits, pw as usize * ph as usize * 4);
            let stride = pw as usize;
            for sy in 0..sh {
                let y0 = sy * div;
                for sx in 0..sw {
                    let x0 = sx * div;
                    let (mut b, mut g, mut r, mut n) = (0u32, 0u32, 0u32, 0u32);
                    for dy in (0..div).step_by(2) {
                        let py = (y0 + dy).min(ph as usize - 1);
                        for dx in (0..div).step_by(2) {
                            let px = (x0 + dx).min(stride - 1);
                            let idx = (py * stride + px) * 4;
                            b += src[idx] as u32;
                            g += src[idx + 1] as u32;
                            r += src[idx + 2] as u32;
                            n += 1;
                        }
                    }
                    let di = (sy * sw + sx) * 4;
                    small[di] = (b / n) as u8;
                    small[di + 1] = (g / n) as u8;
                    small[di + 2] = (r / n) as u8;
                    small[di + 3] = 255;
                }
            }
        }

        // Release GDI DIB immediately before uploading tiny bitmap
        drop(dc_rt);
        unsafe {
            let _ = SelectObject(dc, bmp_gdi.1);
            let _ = DeleteObject(bmp_gdi.0.into());
            let _ = DeleteDC(dc);
        }

        let mut tmp = vec![0u8; sw * sh * 4];
        for _ in 0..3 {
            box_blur_h(&small, &mut tmp, sw, sh, 3);
            box_blur_v(&tmp, &mut small, sw, sh, 3);
        }

        if let Some(rt) = &self.rt {
            let bprops = D2D1_BITMAP_PROPERTIES {
                pixelFormat: D2D1_PIXEL_FORMAT {
                    format: DXGI_FORMAT_B8G8R8A8_UNORM,
                    alphaMode: D2D1_ALPHA_MODE_IGNORE,
                },
                dpiX: 96.0,
                dpiY: 96.0,
            };
            if let Ok(bmp) = unsafe {
                rt.CreateBitmap(
                    D2D_SIZE_U { width: sw as u32, height: sh as u32 },
                    Some(small.as_ptr() as *const _),
                    (sw * 4) as u32,
                    &bprops,
                )
            } {
                self.blur_cache = Some((cache_key, bmp));
            }
        }
    }

    pub fn begin(&self, clear: Rgba) {
        if let Some(rt) = &self.rt {
            unsafe {
                rt.BeginDraw();
                rt.SetTransform(&Matrix3x2::identity());
                rt.Clear(Some(&clear.to_d2d()));
            }
        }
    }

    pub fn end(&mut self) {
        if let Some(rt) = &self.rt {
            let res = unsafe { rt.EndDraw(None, None) };
            if res.is_err() {
                self.hwnd_rt = None;
                self.rt = None;
                self.brush = None;
                self.rich_brushes = [None, None, None, None];
                self.blur_cache = None;
            }
        }
    }

    pub fn push_clip(&self, r: Rect) {
        if let Some(rt) = &self.rt {
            unsafe {
                rt.PushAxisAlignedClip(&r.to_d2d(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            }
        }
    }

    pub fn pop_clip(&self) {
        if let Some(rt) = &self.rt {
            unsafe {
                rt.PopAxisAlignedClip();
            }
        }
    }

    pub fn set_translate(&self, dx: f32, dy: f32) {
        if let Some(rt) = &self.rt {
            unsafe {
                rt.SetTransform(&Matrix3x2::translation(dx, dy));
            }
        }
    }

    fn set_color(&self, c: Rgba) -> Option<(&ID2D1RenderTarget, &ID2D1SolidColorBrush)> {
        let rt = self.rt.as_ref()?;
        let b = self.brush.as_ref()?;
        unsafe {
            b.SetColor(&c.to_d2d());
        }
        Some((rt, b))
    }

    pub fn fill_rect(&self, r: Rect, c: Rgba) {
        if let Some((rt, b)) = self.set_color(c) {
            unsafe {
                rt.FillRectangle(&r.to_d2d(), b);
            }
        }
    }

    pub fn fill_round(&self, r: Rect, radius: f32, c: Rgba) {
        if let Some((rt, b)) = self.set_color(c) {
            let rr = D2D1_ROUNDED_RECT {
                rect: r.to_d2d(),
                radiusX: radius,
                radiusY: radius,
            };
            unsafe {
                rt.FillRoundedRectangle(&rr, b);
            }
        }
    }

    pub fn stroke_round(&self, r: Rect, radius: f32, c: Rgba, width: f32) {
        if let Some((rt, b)) = self.set_color(c) {
            let rr = D2D1_ROUNDED_RECT {
                rect: r.to_d2d(),
                radiusX: radius,
                radiusY: radius,
            };
            unsafe {
                rt.DrawRoundedRectangle(&rr, b, width, None);
            }
        }
    }

    pub fn draw_card(&self, r: Rect, radius: f32, theme: &Theme) {
        // Layered subtle shadow for crisp elevation
        self.fill_round(
            Rect::new(r.x, r.y + 3.0, r.w, r.h + 1.0),
            radius + 1.0,
            theme.shadow.with_a(if theme.dark { 0.28 } else { 0.055 }),
        );
        self.fill_round(
            Rect::new(r.x, r.y + 1.5, r.w, r.h),
            radius,
            theme.shadow.with_a(if theme.dark { 0.18 } else { 0.045 }),
        );
        self.fill_round(r, radius, theme.bg_surface);
        self.stroke_round(r.inset(0.5), radius, theme.border, 1.0);
        if theme.dark {
            // Top subtle specular rim
            self.draw_line(
                r.x + radius,
                r.y + 1.0,
                r.x + r.w - radius,
                r.y + 1.0,
                Rgba(1.0, 1.0, 1.0, 0.06),
                1.0,
            );
        }
    }

    pub fn fill_circle(&self, cx: f32, cy: f32, rad: f32, c: Rgba) {
        if let Some((rt, b)) = self.set_color(c) {
            let e = D2D1_ELLIPSE {
                point: Vector2 { X: cx, Y: cy },
                radiusX: rad,
                radiusY: rad,
            };
            unsafe {
                rt.FillEllipse(&e, b);
            }
        }
    }

    pub fn stroke_circle(&self, cx: f32, cy: f32, rad: f32, c: Rgba, width: f32) {
        if let Some((rt, b)) = self.set_color(c) {
            let e = D2D1_ELLIPSE {
                point: Vector2 { X: cx, Y: cy },
                radiusX: rad,
                radiusY: rad,
            };
            unsafe {
                rt.DrawEllipse(&e, b, width, None);
            }
        }
    }

    pub fn draw_line(&self, x1: f32, y1: f32, x2: f32, y2: f32, c: Rgba, width: f32) {
        if let Some((rt, b)) = self.set_color(c) {
            unsafe {
                rt.DrawLine(
                    Vector2 { X: x1, Y: y1 },
                    Vector2 { X: x2, Y: y2 },
                    b,
                    width,
                    self.round_stroke.as_ref(),
                );
            }
        }
    }

    fn make_linear_gradient(
        &self,
        x1: f32,
        y1: f32,
        x2: f32,
        y2: f32,
        c1: Rgba,
        c2: Rgba,
    ) -> Option<ID2D1LinearGradientBrush> {
        let rt = self.rt.as_ref()?;
        let stops = [
            D2D1_GRADIENT_STOP {
                position: 0.0,
                color: c1.to_d2d(),
            },
            D2D1_GRADIENT_STOP {
                position: 1.0,
                color: c2.to_d2d(),
            },
        ];
        unsafe {
            let col = rt
                .CreateGradientStopCollection(&stops, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP)
                .ok()?;
            let lg = D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES {
                startPoint: Vector2 { X: x1, Y: y1 },
                endPoint: Vector2 { X: x2, Y: y2 },
            };
            let bp = D2D1_BRUSH_PROPERTIES {
                opacity: 1.0,
                transform: Matrix3x2::identity(),
            };
            rt.CreateLinearGradientBrush(&lg, Some(&bp), &col).ok()
        }
    }

    pub fn fill_round_gradient(
        &self,
        r: Rect,
        radius: f32,
        x1: f32,
        y1: f32,
        x2: f32,
        y2: f32,
        c1: Rgba,
        c2: Rgba,
    ) {
        let Some(rt) = self.rt.as_ref() else { return };
        let Some(gb) = self.make_linear_gradient(x1, y1, x2, y2, c1, c2) else {
            return;
        };
        let rr = D2D1_ROUNDED_RECT {
            rect: r.to_d2d(),
            radiusX: radius,
            radiusY: radius,
        };
        unsafe {
            rt.FillRoundedRectangle(&rr, &gb);
        }
    }

    fn get_format(&mut self, key: FontKey) -> Option<&IDWriteTextFormat> {
        if !self.formats.contains_key(&key) {
            let family: PCWSTR = if key.kind == 1 {
                w!("Cascadia Mono")
            } else {
                w!("Microsoft YaHei UI")
            };
            let weight = match key.weight {
                1 => DWRITE_FONT_WEIGHT_MEDIUM,
                2 => DWRITE_FONT_WEIGHT_SEMI_BOLD,
                3 => DWRITE_FONT_WEIGHT_BOLD,
                _ => DWRITE_FONT_WEIGHT_NORMAL,
            };
            let fmt = unsafe {
                self.dwrite.CreateTextFormat(
                    family,
                    None,
                    weight,
                    DWRITE_FONT_STYLE_NORMAL,
                    DWRITE_FONT_STRETCH_NORMAL,
                    key.size_q as f32 / 2.0,
                    w!("zh-CN"),
                )
            }
            .ok()?;
            unsafe {
                let _ = fmt.SetTextAlignment(match key.align {
                    1 => DWRITE_TEXT_ALIGNMENT_CENTER,
                    2 => DWRITE_TEXT_ALIGNMENT_TRAILING,
                    _ => DWRITE_TEXT_ALIGNMENT_LEADING,
                });
                let _ = fmt.SetParagraphAlignment(match key.valign {
                    1 => DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                    _ => DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                });
                let _ = fmt.SetWordWrapping(if key.wrap {
                    DWRITE_WORD_WRAPPING_WRAP
                } else {
                    DWRITE_WORD_WRAPPING_NO_WRAP
                });
            }
            self.formats.insert(key, fmt);
        }
        self.formats.get(&key)
    }

    pub fn text(&mut self, s: &str, r: Rect, size: f32, weight: u8, mono: bool, align: u8, c: Rgba) {
        self.text_v(s, r, size, weight, mono, align, 0, c);
    }

    pub fn text_v(
        &mut self,
        s: &str,
        r: Rect,
        size: f32,
        weight: u8,
        mono: bool,
        align: u8,
        valign: u8,
        c: Rgba,
    ) {
        self.text_inner(s, r, size, weight, mono, align, valign, false, c);
    }

    pub fn text_wrap(
        &mut self,
        s: &str,
        r: Rect,
        size: f32,
        weight: u8,
        mono: bool,
        align: u8,
        valign: u8,
        c: Rgba,
    ) {
        self.text_inner(s, r, size, weight, mono, align, valign, true, c);
    }

    pub fn measure_mono_wrap_height(&mut self, s: &str, max_w: f32, size: f32) -> f32 {
        let key = FontKey {
            kind: 1,
            size_q: (size * 2.0).round() as u16,
            weight: 0,
            align: 0,
            valign: 1,
            wrap: true,
        };
        let Some(fmt) = self.get_format(key).cloned() else {
            return size * 1.4;
        };
        let wide: Vec<u16> = s.encode_utf16().collect();
        let Ok(layout) = (unsafe { self.dwrite.CreateTextLayout(&wide, &fmt, max_w.max(10.0), 4096.0) }) else {
            return size * 1.4;
        };
        let mut metrics = DWRITE_TEXT_METRICS::default();
        if unsafe { layout.GetMetrics(&mut metrics).is_ok() } {
            metrics.height.max(size * 1.3)
        } else {
            size * 1.4
        }
    }

    /// Draws styled inline spans using DirectWrite IDWriteTextLayout with real wrapping,
    /// per-span bold/italic/monospace/underline/accent color, returning the measured height.
    pub fn draw_rich_spans(
        &mut self,
        spans: &[crate::richtext::TextSpan],
        x: f32,
        y: f32,
        max_w: f32,
        size: f32,
        is_heading: bool,
        t: &Theme,
        base_color: Rgba,
    ) -> f32 {
        use crate::richtext::SpanStyle;

        let mut full = String::new();
        let mut ranges: Vec<(DWRITE_TEXT_RANGE, SpanStyle)> = Vec::with_capacity(spans.len());
        let mut utf16_pos = 0u32;
        for sp in spans {
            let len = sp.text.encode_utf16().count() as u32;
            if len == 0 {
                continue;
            }
            full.push_str(&sp.text);
            ranges.push((
                DWRITE_TEXT_RANGE {
                    startPosition: utf16_pos,
                    length: len,
                },
                sp.style,
            ));
            utf16_pos += len;
        }
        if full.is_empty() {
            return 0.0;
        }

        let base_weight = if is_heading { 3 } else { 0 };
        let key = FontKey {
            kind: 0,
            size_q: (size * 2.0).round() as u16,
            weight: base_weight,
            align: 0,
            valign: 1,
            wrap: true,
        };
        let Some(fmt) = self.get_format(key).cloned() else {
            return size * 1.4;
        };
        let Some(rt) = self.rt.clone() else {
            return size * 1.4;
        };
        let wide: Vec<u16> = full.encode_utf16().collect();
        let Ok(layout) = (unsafe { self.dwrite.CreateTextLayout(&wide, &fmt, max_w.max(10.0), 4096.0) }) else {
            return size * 1.4;
        };

        let base_brush = self.rich_brushes[0].clone();
        let bold_brush = self.rich_brushes[1].clone();
        let code_brush = self.rich_brushes[2].clone();
        let link_brush = self.rich_brushes[3].clone();
        unsafe {
            if let Some(b) = &base_brush { b.SetColor(&base_color.to_d2d()); }
            if let Some(b) = &bold_brush { b.SetColor(&t.text.to_d2d()); }
            if let Some(b) = &code_brush { b.SetColor(&t.accent.lerp(t.text, 0.35).to_d2d()); }
            if let Some(b) = &link_brush { b.SetColor(&t.accent.to_d2d()); }
        }

        unsafe {
            for (range, style) in &ranges {
                match style {
                    SpanStyle::Normal => {}
                    SpanStyle::Bold => {
                        let _ = layout.SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, *range);
                        if let Some(b) = &bold_brush {
                            let unk: windows::core::IUnknown = b.cast().unwrap();
                            let _ = layout.SetDrawingEffect(Some(&unk), *range);
                        }
                    }
                    SpanStyle::Italic => {
                        let _ = layout.SetFontStyle(DWRITE_FONT_STYLE_ITALIC, *range);
                    }
                    SpanStyle::Code => {
                        let _ = layout.SetFontFamilyName(w!("Cascadia Mono"), *range);
                        let _ = layout.SetFontSize((size - 0.5).max(9.0), *range);
                        let _ = layout.SetFontWeight(DWRITE_FONT_WEIGHT_MEDIUM, *range);
                        if let Some(b) = &code_brush {
                            let unk: windows::core::IUnknown = b.cast().unwrap();
                            let _ = layout.SetDrawingEffect(Some(&unk), *range);
                        }
                    }
                    SpanStyle::Link => {
                        let _ = layout.SetUnderline(true, *range);
                        if let Some(b) = &link_brush {
                            let unk: windows::core::IUnknown = b.cast().unwrap();
                            let _ = layout.SetDrawingEffect(Some(&unk), *range);
                        }
                    }
                }
            }
            if let Some(b) = &base_brush {
                rt.DrawTextLayout(
                    Vector2 { X: x, Y: y },
                    &layout,
                    b,
                    D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT,
                );
            }
        }

        let mut metrics = DWRITE_TEXT_METRICS::default();
        if unsafe { layout.GetMetrics(&mut metrics).is_ok() } {
            metrics.height.max(size * 1.35)
        } else {
            size * 1.4
        }
    }

    fn text_inner(
        &mut self,
        s: &str,
        r: Rect,
        size: f32,
        weight: u8,
        mono: bool,
        align: u8,
        valign: u8,
        wrap: bool,
        c: Rgba,
    ) {
        let key = FontKey {
            kind: u8::from(mono),
            size_q: (size * 2.0).round() as u16,
            weight,
            align,
            valign,
            wrap,
        };
        let Some(fmt) = self.get_format(key).cloned() else {
            return;
        };
        let Some((rt, b)) = self.set_color(c) else {
            return;
        };
        let wide: Vec<u16> = s.encode_utf16().collect();
        unsafe {
            rt.DrawText(
                &wide,
                &fmt,
                &r.to_d2d(),
                b,
                D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT,
                DWRITE_MEASURING_MODE_NATURAL,
            );
        }
    }

    pub fn draw_spline(&self, pts: &[(f32, f32)], stroke: Rgba, stroke_w: f32, fill_bottom: Option<(f32, Rgba, Rgba)>, smooth: bool) {
        if pts.len() < 2 {
            return;
        }
        let Some(rt) = self.rt.as_ref() else { return };
        let Some(b) = self.brush.as_ref() else { return };

        // Optional area gradient fill
        if let Some((base_y, top_c, bot_c)) = fill_bottom {
            if let Ok(geo) = unsafe { self.d2d.CreatePathGeometry() } {
                if let Ok(sink) = unsafe { geo.Open() } {
                    unsafe {
                        sink.BeginFigure(Vector2 { X: pts[0].0, Y: base_y }, D2D1_FIGURE_BEGIN_FILLED);
                        sink.AddLine(Vector2 { X: pts[0].0, Y: pts[0].1 });
                        add_curve_segments(&sink, pts, smooth);
                        sink.AddLine(Vector2 { X: pts.last().unwrap().0, Y: base_y });
                        sink.EndFigure(D2D1_FIGURE_END_CLOSED);
                        let _ = sink.Close();
                    }
                    let min_y = pts.iter().map(|p| p.1).fold(base_y, f32::min);
                    if let Some(gb) = self.make_linear_gradient(0.0, min_y, 0.0, base_y, top_c, bot_c) {
                        unsafe {
                            rt.FillGeometry(&geo, &gb, None);
                        }
                    }
                }
            }
        }

        // Crisp anti-aliased stroke
        if let Ok(geo) = unsafe { self.d2d.CreatePathGeometry() } {
            if let Ok(sink) = unsafe { geo.Open() } {
                unsafe {
                    sink.BeginFigure(Vector2 { X: pts[0].0, Y: pts[0].1 }, D2D1_FIGURE_BEGIN_HOLLOW);
                    add_curve_segments(&sink, pts, smooth);
                    sink.EndFigure(D2D1_FIGURE_END_OPEN);
                    let _ = sink.Close();
                    b.SetColor(&stroke.to_d2d());
                    rt.DrawGeometry(&geo, b, stroke_w, self.round_stroke.as_ref());
                }
            }
        }
    }

    pub fn draw_icon(&self, icon: Icon, cx: f32, cy: f32, s: f32, c: Rgba, w: f32) {
        let h = s * 0.5;
        match icon {
            Icon::Bolt => {
                let pts = [
                    (cx - h, cy + h * 0.15),
                    (cx - h * 0.35, cy + h * 0.15),
                    (cx - h * 0.1, cy - h * 0.85),
                    (cx + h * 0.25, cy + h * 0.75),
                    (cx + h * 0.5, cy + h * 0.15),
                    (cx + h, cy + h * 0.15),
                ];
                self.draw_spline(&pts, c, w, None, false);
            }
            Icon::Activity => {
                let pts = [
                    (cx - h, cy),
                    (cx - h * 0.45, cy),
                    (cx - h * 0.2, cy - h * 0.72),
                    (cx + h * 0.2, cy + h * 0.72),
                    (cx + h * 0.48, cy),
                    (cx + h, cy),
                ];
                self.draw_spline(&pts, c, w, None, false);
            }
            Icon::History => {
                self.stroke_circle(cx, cy, h * 0.78, c, w);
                self.draw_line(cx, cy - h * 0.4, cx, cy, c, w);
                self.draw_line(cx, cy, cx + h * 0.32, cy + h * 0.2, c, w);
            }
            Icon::Sliders => {
                for (i, kx) in [-0.35f32, 0.3f32, -0.1f32].iter().enumerate() {
                    let yy = cy + (i as f32 - 1.0) * h * 0.56;
                    self.draw_line(cx - h * 0.8, yy, cx + h * 0.8, yy, c, w);
                    self.fill_circle(cx + kx * h, yy, w * 1.45, c);
                }
            }
            Icon::Upload => {
                self.draw_line(cx, cy + h * 0.25, cx, cy - h * 0.65, c, w);
                self.draw_line(cx, cy - h * 0.65, cx - h * 0.42, cy - h * 0.22, c, w);
                self.draw_line(cx, cy - h * 0.65, cx + h * 0.42, cy - h * 0.22, c, w);
                let base = [
                    (cx - h * 0.75, cy + h * 0.3),
                    (cx - h * 0.75, cy + h * 0.72),
                    (cx + h * 0.75, cy + h * 0.72),
                    (cx + h * 0.75, cy + h * 0.3),
                ];
                self.draw_spline(&base, c, w, None, false);
            }
            Icon::Terminal => {
                let chev = [
                    (cx - h * 0.65, cy - h * 0.42),
                    (cx - h * 0.15, cy),
                    (cx - h * 0.65, cy + h * 0.42),
                ];
                self.draw_spline(&chev, c, w, None, false);
                self.draw_line(cx + h * 0.05, cy + h * 0.42, cx + h * 0.68, cy + h * 0.42, c, w);
            }
            Icon::Refresh => {
                self.stroke_circle(cx, cy, h * 0.68, c, w);
                self.draw_line(cx + h * 0.4, cy - h * 0.62, cx + h * 0.7, cy - h * 0.2, c, w);
                self.draw_line(cx + h * 0.4, cy - h * 0.62, cx + h * 0.05, cy - h * 0.48, c, w);
            }
            Icon::Sun => {
                self.stroke_circle(cx, cy, h * 0.38, c, w);
                for k in 0..8 {
                    let a = k as f32 * std::f32::consts::FRAC_PI_4;
                    let (sa, ca) = a.sin_cos();
                    self.draw_line(cx + ca * h * 0.6, cy + sa * h * 0.6, cx + ca * h * 0.85, cy + sa * h * 0.85, c, w);
                }
            }
            Icon::Min => self.draw_line(cx - h * 0.92, cy, cx + h * 0.92, cy, c, w),
            Icon::Max => {
                let side = s * 0.86;
                let r = (side * 0.12).min(1.5);
                self.stroke_round(Rect::new(cx - side * 0.5, cy - side * 0.5, side, side), r, c, w);
            }
            Icon::Close => {
                let d = h * 0.86;
                self.draw_line(cx - d, cy - d, cx + d, cy + d, c, w);
                self.draw_line(cx + d, cy - d, cx - d, cy + d, c, w);
            }
            Icon::Chevron => {
                let pts = [
                    (cx - h * 0.42, cy - h * 0.2),
                    (cx, cy + h * 0.25),
                    (cx + h * 0.42, cy - h * 0.2),
                ];
                self.draw_spline(&pts, c, w, None, false);
            }
        }
    }

    pub fn draw_moon_with_bg(&self, cx: f32, cy: f32, s: f32, c: Rgba, bg: Rgba) {
        let h = s * 0.5;
        self.fill_circle(cx, cy, h * 0.68, c);
        self.fill_circle(cx + h * 0.30, cy - h * 0.22, h * 0.55, bg);
    }
}

unsafe fn add_curve_segments(
    sink: &windows::Win32::Graphics::Direct2D::ID2D1GeometrySink,
    pts: &[(f32, f32)],
    smooth: bool,
) {
    if !smooth || pts.len() < 3 {
        for p in &pts[1..] {
            sink.AddLine(Vector2 { X: p.0, Y: p.1 });
        }
        return;
    }
    for i in 0..(pts.len() - 1) {
        let p0 = if i == 0 { pts[0] } else { pts[i - 1] };
        let p1 = pts[i];
        let p2 = pts[i + 1];
        let p3 = if i + 2 < pts.len() { pts[i + 2] } else { pts[pts.len() - 1] };
        let c1 = Vector2 {
            X: p1.0 + (p2.0 - p0.0) / 6.0,
            Y: p1.1 + (p2.1 - p0.1) / 6.0,
        };
        let c2 = Vector2 {
            X: p2.0 - (p3.0 - p1.0) / 6.0,
            Y: p2.1 - (p3.1 - p1.1) / 6.0,
        };
        sink.AddBezier(&D2D1_BEZIER_SEGMENT {
            point1: c1,
            point2: c2,
            point3: Vector2 { X: p2.0, Y: p2.1 },
        });
    }
}

fn box_blur_h(src: &[u8], dst: &mut [u8], w: usize, h: usize, rad: usize) {
    let win = (rad * 2 + 1) as u32;
    for y in 0..h {
        let row = y * w;
        for x in 0..w {
            let (mut b, mut g, mut r) = (0u32, 0u32, 0u32);
            for d in -(rad as isize)..=(rad as isize) {
                let sx = (x as isize + d).clamp(0, w as isize - 1) as usize;
                let idx = (row + sx) * 4;
                b += src[idx] as u32;
                g += src[idx + 1] as u32;
                r += src[idx + 2] as u32;
            }
            let di = (row + x) * 4;
            dst[di] = (b / win) as u8;
            dst[di + 1] = (g / win) as u8;
            dst[di + 2] = (r / win) as u8;
            dst[di + 3] = 255;
        }
    }
}

fn box_blur_v(src: &[u8], dst: &mut [u8], w: usize, h: usize, rad: usize) {
    let win = (rad * 2 + 1) as u32;
    for y in 0..h {
        for x in 0..w {
            let (mut b, mut g, mut r) = (0u32, 0u32, 0u32);
            for d in -(rad as isize)..=(rad as isize) {
                let sy = (y as isize + d).clamp(0, h as isize - 1) as usize;
                let idx = (sy * w + x) * 4;
                b += src[idx] as u32;
                g += src[idx + 1] as u32;
                r += src[idx + 2] as u32;
            }
            let di = (y * w + x) * 4;
            dst[di] = (b / win) as u8;
            dst[di + 1] = (g / win) as u8;
            dst[di + 2] = (r / win) as u8;
            dst[di + 3] = 255;
        }
    }
}
