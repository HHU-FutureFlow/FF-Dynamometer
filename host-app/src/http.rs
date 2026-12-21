use std::ffi::c_void;
use windows::core::PCWSTR;
use windows::Win32::Networking::WinHttp::{
    WinHttpCloseHandle, WinHttpConnect, WinHttpOpen, WinHttpOpenRequest, WinHttpQueryDataAvailable,
    WinHttpQueryHeaders, WinHttpReadData, WinHttpReceiveResponse, WinHttpSendRequest,
    WinHttpSetTimeouts, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_FLAG_SECURE,
    WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_QUERY_STATUS_CODE,
};

struct Handle(*mut c_void);
impl Drop for Handle {
    fn drop(&mut self) {
        if !self.0.is_null() {
            unsafe {
                let _ = WinHttpCloseHandle(self.0);
            }
        }
    }
}

fn to_wide(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(std::iter::once(0)).collect()
}

pub struct ParsedUrl {
    pub https: bool,
    pub host: String,
    pub port: u16,
    pub path: String,
}

pub fn parse_safe_url(raw: &str) -> Result<ParsedUrl, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return Err("URL 不能为空".into());
    }
    let (https, rest) = if let Some(r) = trimmed.strip_prefix("https://") {
        (true, r)
    } else if let Some(r) = trimmed.strip_prefix("http://") {
        (false, r)
    } else {
        return Err("仅允许 https://（或本地调试 http://localhost）".into());
    };
    let (authority, path) = match rest.find('/') {
        Some(i) => (&rest[..i], &rest[i..]),
        None => (rest, "/"),
    };
    let authority = authority.split('?').next().unwrap_or(authority);
    let (host, port) = if let Some(i) = authority.rfind(':') {
        let h = &authority[..i];
        let p = authority[i + 1..]
            .parse::<u16>()
            .map_err(|_| format!("无效端口: {trimmed}"))?;
        (h.to_string(), p)
    } else {
        (authority.to_string(), if https { 443 } else { 80 })
    };
    if host.is_empty() {
        return Err(format!("URL 格式无效: {trimmed}"));
    }
    if !https && host != "localhost" && host != "127.0.0.1" {
        return Err("仅允许 https://（或本地调试 http://localhost）".into());
    }
    Ok(ParsedUrl {
        https,
        host,
        port,
        path: path.to_string(),
    })
}

pub fn validate_safe_url(raw: &str, allow_empty: bool) -> Result<String, String> {
    let trimmed = raw.trim();
    if trimmed.is_empty() {
        return if allow_empty {
            Ok(String::new())
        } else {
            Err("URL 不能为空".into())
        };
    }
    let _ = parse_safe_url(trimmed)?;
    Ok(trimmed.trim_end_matches('/').to_string())
}

pub fn get_bytes<F>(url: &str, max_bytes: usize, timeout_ms: i32, mut on_progress: F) -> Result<Vec<u8>, String>
where
    F: FnMut(usize, usize),
{
    let parsed = parse_safe_url(url)?;
    let ua = to_wide(concat!("FF-PowerMeter/", env!("CARGO_PKG_VERSION")));
    let host = to_wide(&parsed.host);
    let verb = to_wide("GET");
    let path = to_wide(&parsed.path);
    let hdr = to_wide("Accept: */*\r\nCache-Control: no-cache\r\n");

    let session = Handle(unsafe {
        WinHttpOpen(
            PCWSTR(ua.as_ptr()),
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            PCWSTR::null(),
            PCWSTR::null(),
            0,
        )
    });
    if session.0.is_null() {
        return Err("WinHTTP 初始化失败".into());
    }
    unsafe {
        let _ = WinHttpSetTimeouts(session.0, timeout_ms, timeout_ms, timeout_ms, timeout_ms);
    }

    let conn = Handle(unsafe { WinHttpConnect(session.0, PCWSTR(host.as_ptr()), parsed.port, 0) });
    if conn.0.is_null() {
        return Err(format!("连接 {} 失败", parsed.host));
    }

    let flags = if parsed.https { WINHTTP_FLAG_SECURE } else { Default::default() };
    let req = Handle(unsafe {
        WinHttpOpenRequest(
            conn.0,
            PCWSTR(verb.as_ptr()),
            PCWSTR(path.as_ptr()),
            PCWSTR::null(),
            PCWSTR::null(),
            std::ptr::null(),
            flags,
        )
    });
    if req.0.is_null() {
        return Err("创建 HTTP 请求失败".into());
    }

    let ok = unsafe {
        WinHttpSendRequest(
            req.0,
            Some(&hdr[..hdr.len() - 1]),
            None,
            0,
            0,
            0,
        )
        .is_ok()
    };
    if !ok {
        return Err("网络请求发送失败".into());
    }
    if unsafe { WinHttpReceiveResponse(req.0, std::ptr::null_mut()).is_err() } {
        return Err("等待响应失败".into());
    }

    let mut status: u32 = 0;
    let mut status_len = std::mem::size_of::<u32>() as u32;
    let _ = unsafe {
        WinHttpQueryHeaders(
            req.0,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            PCWSTR::null(),
            Some(&mut status as *mut u32 as *mut c_void),
            &mut status_len,
            std::ptr::null_mut(),
        )
    };
    if !(200..300).contains(&status) {
        return Err(format!("HTTP {status}"));
    }

    let mut content_len: u32 = 0;
    let mut cl_len = std::mem::size_of::<u32>() as u32;
    let has_cl = unsafe {
        WinHttpQueryHeaders(
            req.0,
            WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
            PCWSTR::null(),
            Some(&mut content_len as *mut u32 as *mut c_void),
            &mut cl_len,
            std::ptr::null_mut(),
        )
        .is_ok()
    };
    let expected = if has_cl { content_len as usize } else { 0 };
    if expected > max_bytes {
        return Err("远端文件超出大小限制".into());
    }

    let mut out = Vec::with_capacity(expected.min(256 * 1024));
    let mut chunk = vec![0u8; 16 * 1024];
    loop {
        let mut avail: u32 = 0;
        if unsafe { WinHttpQueryDataAvailable(req.0, &mut avail).is_err() } {
            return Err("读取响应中断".into());
        }
        if avail == 0 {
            break;
        }
        let want = (avail as usize).min(chunk.len());
        let mut read: u32 = 0;
        if unsafe {
            WinHttpReadData(
                req.0,
                chunk.as_mut_ptr() as *mut c_void,
                want as u32,
                &mut read,
            )
            .is_err()
        } {
            return Err("下载数据中断".into());
        }
        if read == 0 {
            break;
        }
        if out.len() + read as usize > max_bytes {
            return Err("下载数据超出大小限制".into());
        }
        out.extend_from_slice(&chunk[..read as usize]);
        on_progress(out.len(), expected.max(out.len()));
    }
    Ok(out)
}

pub fn looks_like_html(body: &str) -> bool {
    let head: String = body
        .trim_start_matches('\u{feff}')
        .trim_start()
        .chars()
        .take(256)
        .collect::<String>()
        .to_ascii_lowercase();
    head.starts_with("<!doctype html")
        || head.starts_with("<html")
        || head.starts_with("<head")
        || head.starts_with("<body")
        || (head.starts_with("<!--") && head.contains("<html"))
}

pub fn get_text(url: &str, timeout_ms: i32) -> Result<String, String> {
    let bytes = get_bytes(url, 2 * 1024 * 1024, timeout_ms, |_, _| {})?;
    let text = String::from_utf8(bytes).map_err(|_| "响应不是有效 UTF-8".to_string())?;
    Ok(text.strip_prefix('\u{feff}').unwrap_or(&text).to_string())
}
