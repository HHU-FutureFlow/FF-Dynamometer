use crate::gfx::{Gfx, Rect, Theme};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SpanStyle {
    Normal,
    Bold,
    Italic,
    Code,
    Link,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TextSpan {
    pub text: String,
    pub style: SpanStyle,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Block {
    Heading {
        level: u8,
        spans: Vec<TextSpan>,
    },
    Paragraph {
        spans: Vec<TextSpan>,
    },
    ListItem {
        depth: u8,
        ordered: Option<u32>,
        spans: Vec<TextSpan>,
    },
    CodeBlock {
        text: String,
    },
    Quote {
        spans: Vec<TextSpan>,
    },
    Rule,
}

pub fn strip_dangerous_html(input: &str) -> String {
    let trimmed = input.strip_prefix('\u{feff}').unwrap_or(input);
    let no_scripts = strip_html_block(trimmed, "script");
    strip_html_block(&no_scripts, "style")
}

fn strip_html_block(input: &str, tag: &str) -> String {
    let open = format!("<{tag}");
    let close = format!("</{tag}>");
    let lower = input.to_ascii_lowercase();
    let mut out = String::with_capacity(input.len());
    let mut pos = 0;
    while pos < input.len() {
        let Some(rel) = lower[pos..].find(&open) else {
            out.push_str(&input[pos..]);
            break;
        };
        let start = pos + rel;
        let after = start + open.len();
        let valid_boundary = lower.as_bytes().get(after).is_some_and(|b| {
            matches!(b, b'>' | b' ' | b'\t' | b'\r' | b'\n' | b'/')
        });
        if !valid_boundary {
            out.push_str(&input[pos..after]);
            pos = after;
            continue;
        }
        out.push_str(&input[pos..start]);
        if let Some(end_rel) = lower[after..].find(&close) {
            pos = after + end_rel + close.len();
        } else {
            break;
        }
    }
    out
}

pub fn decode_html_entities(input: &str) -> String {
    let mut out = String::with_capacity(input.len());
    let bytes = input.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'&' {
            if let Some(semi_rel) = input[i..].find(';') {
                if semi_rel <= 12 {
                    let ent = &input[i + 1..i + semi_rel];
                    let decoded = match ent {
                        "amp" => Some("&".to_string()),
                        "lt" => Some("<".to_string()),
                        "gt" => Some(">".to_string()),
                        "quot" => Some("\"".to_string()),
                        "apos" | "#39" | "#x27" | "#X27" => Some("'".to_string()),
                        "nbsp" => Some(" ".to_string()),
                        "ndash" => Some("–".to_string()),
                        "mdash" => Some("—".to_string()),
                        "hellip" => Some("…".to_string()),
                        s if s.starts_with("#x") || s.starts_with("#X") => {
                            u32::from_str_radix(&s[2..], 16)
                                .ok()
                                .and_then(char::from_u32)
                                .map(|c| c.to_string())
                        }
                        s if s.starts_with('#') => s[1..]
                            .parse::<u32>()
                            .ok()
                            .and_then(char::from_u32)
                            .map(|c| c.to_string()),
                        _ => None,
                    };
                    if let Some(ch) = decoded {
                        out.push_str(&ch);
                        i += semi_rel + 1;
                        continue;
                    }
                }
            }
        }
        let ch = input[i..].chars().next().unwrap();
        out.push(ch);
        i += ch.len_utf8();
    }
    out
}

fn contains_html_tags(s: &str) -> bool {
    let lower = s.to_ascii_lowercase();
    for tag in [
        "<h1", "<h2", "<h3", "<h4", "<h5", "<h6", "<p>", "<p ", "<ul", "<ol", "<li", "<br",
        "<pre", "<code", "<strong", "<b ", "<b>", "<em", "<i ", "<i>", "<a ", "<blockquote",
        "<div", "<hr",
    ] {
        if lower.contains(tag) {
            return true;
        }
    }
    false
}

fn push_span(spans: &mut Vec<TextSpan>, text: &str, style: SpanStyle) {
    if text.is_empty() {
        return;
    }
    if let Some(last) = spans.last_mut() {
        if last.style == style {
            last.text.push_str(text);
            return;
        }
    }
    spans.push(TextSpan {
        text: text.to_string(),
        style,
    });
}

fn normalize_inline_ws(raw: &str, preserve: bool) -> String {
    if preserve {
        return raw.to_string();
    }
    let mut out = String::with_capacity(raw.len());
    let mut last_ws = false;
    for ch in raw.chars() {
        if ch.is_whitespace() {
            if !last_ws {
                out.push(' ');
                last_ws = true;
            }
        } else {
            out.push(ch);
            last_ws = false;
        }
    }
    out
}

fn trim_spans(spans: &mut Vec<TextSpan>) {
    while let Some(first) = spans.first_mut() {
        let trimmed = first.text.trim_start().to_string();
        if trimmed.is_empty() {
            spans.remove(0);
        } else {
            first.text = trimmed;
            break;
        }
    }
    while let Some(last) = spans.last_mut() {
        let trimmed = last.text.trim_end().to_string();
        if trimmed.is_empty() {
            spans.pop();
        } else {
            last.text = trimmed;
            break;
        }
    }
}

pub fn parse_rich_notes(raw: &str) -> Vec<Block> {
    let cleaned = strip_dangerous_html(raw).replace("\r\n", "\n").replace('\r', "\n");
    if cleaned.trim().is_empty() {
        return Vec::new();
    }
    if contains_html_tags(&cleaned) {
        parse_html(&cleaned)
    } else {
        parse_markdown(&cleaned)
    }
}

fn parse_html(input: &str) -> Vec<Block> {
    let mut blocks: Vec<Block> = Vec::new();
    let mut cur_spans: Vec<TextSpan> = Vec::new();
    let mut cur_kind: u8 = 0; // 0=paragraph, 1=heading, 2=li, 3=quote
    let mut cur_level: u8 = 0;
    let mut cur_li_depth: u8 = 0;
    let mut cur_li_ord: Option<u32> = None;

    let mut list_stack: Vec<(bool, u32)> = Vec::new(); // (is_ordered, counter)
    let mut bold_d = 0usize;
    let mut italic_d = 0usize;
    let mut code_d = 0usize;
    let mut link_d = 0usize;
    let mut in_pre = false;
    let mut pre_buf = String::new();
    let mut in_quote = false;

    let active_style = |b: usize, it: usize, c: usize, l: usize| -> SpanStyle {
        if c > 0 {
            SpanStyle::Code
        } else if l > 0 {
            SpanStyle::Link
        } else if b > 0 {
            SpanStyle::Bold
        } else if it > 0 {
            SpanStyle::Italic
        } else {
            SpanStyle::Normal
        }
    };

    let flush = |blocks: &mut Vec<Block>,
                 cur_spans: &mut Vec<TextSpan>,
                 cur_kind: &mut u8,
                 cur_level: u8,
                 cur_li_depth: u8,
                 cur_li_ord: Option<u32>| {
        trim_spans(cur_spans);
        if cur_spans.is_empty() {
            *cur_kind = 0;
            return;
        }
        let spans = std::mem::take(cur_spans);
        match *cur_kind {
            1 => blocks.push(Block::Heading {
                level: cur_level.clamp(1, 6),
                spans,
            }),
            2 => blocks.push(Block::ListItem {
                depth: cur_li_depth,
                ordered: cur_li_ord,
                spans,
            }),
            3 => blocks.push(Block::Quote { spans }),
            _ => blocks.push(Block::Paragraph { spans }),
        }
        *cur_kind = 0;
    };

    let bytes = input.as_bytes();
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'<' {
            let next_ok = bytes
                .get(i + 1)
                .is_some_and(|b| b.is_ascii_alphabetic() || *b == b'/' || *b == b'!' || *b == b'?');
            if next_ok {
                if let Some(end_rel) = input[i..].find('>') {
                    let tag_raw = &input[i + 1..i + end_rel];
                    let tag_clean = tag_raw.trim().trim_end_matches('/').trim();
                    let is_close = tag_clean.starts_with('/');
                    let name = tag_clean
                        .trim_start_matches('/')
                        .split(|c: char| c.is_ascii_whitespace() || c == '/')
                        .next()
                        .unwrap_or("")
                        .to_ascii_lowercase();

                    if in_pre {
                        if is_close && name == "pre" {
                            in_pre = false;
                            let txt = decode_html_entities(&pre_buf);
                            pre_buf.clear();
                            let trimmed = txt.trim_matches('\n').to_string();
                            if !trimmed.is_empty() {
                                blocks.push(Block::CodeBlock { text: trimmed });
                            }
                        } else if name == "br" {
                            pre_buf.push('\n');
                        }
                        i += end_rel + 1;
                        continue;
                    }

                    match name.as_str() {
                        "h1" | "h2" | "h3" | "h4" | "h5" | "h6" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if !is_close {
                                cur_kind = 1;
                                cur_level = name.as_bytes()[1] - b'0';
                            }
                        }
                        "p" | "div" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if in_quote && !is_close {
                                cur_kind = 3;
                            }
                        }
                        "br" => {
                            push_span(&mut cur_spans, "\n", active_style(bold_d, italic_d, code_d, link_d));
                        }
                        "hr" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            blocks.push(Block::Rule);
                        }
                        "ul" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if !is_close {
                                list_stack.push((false, 0));
                            } else {
                                list_stack.pop();
                            }
                        }
                        "ol" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if !is_close {
                                list_stack.push((true, 0));
                            } else {
                                list_stack.pop();
                            }
                        }
                        "li" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if !is_close {
                                cur_kind = 2;
                                cur_li_depth = list_stack.len().saturating_sub(1) as u8;
                                if let Some((ord, cnt)) = list_stack.last_mut() {
                                    if *ord {
                                        *cnt += 1;
                                        cur_li_ord = Some(*cnt);
                                    } else {
                                        cur_li_ord = None;
                                    }
                                } else {
                                    cur_li_ord = None;
                                }
                            }
                        }
                        "blockquote" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            in_quote = !is_close;
                            if in_quote {
                                cur_kind = 3;
                            }
                        }
                        "pre" => {
                            flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
                            if !is_close {
                                in_pre = true;
                                pre_buf.clear();
                            }
                        }
                        "strong" | "b" => {
                            if is_close {
                                bold_d = bold_d.saturating_sub(1);
                            } else {
                                bold_d += 1;
                            }
                        }
                        "em" | "i" => {
                            if is_close {
                                italic_d = italic_d.saturating_sub(1);
                            } else {
                                italic_d += 1;
                            }
                        }
                        "code" => {
                            if is_close {
                                code_d = code_d.saturating_sub(1);
                            } else {
                                code_d += 1;
                            }
                        }
                        "a" => {
                            if is_close {
                                link_d = link_d.saturating_sub(1);
                            } else {
                                link_d += 1;
                            }
                        }
                        _ => {}
                    }
                    i += end_rel + 1;
                    continue;
                }
            }
        }

        let ch_len = input[i..].chars().next().map(char::len_utf8).unwrap_or(1);
        let next_lt = input[i + ch_len..]
            .find('<')
            .map(|rel| i + ch_len + rel)
            .unwrap_or(input.len());
        let chunk = &input[i..next_lt];
        if in_pre {
            pre_buf.push_str(chunk);
        } else {
            let decoded = decode_html_entities(chunk);
            let norm = normalize_inline_ws(&decoded, code_d > 0);
            if !norm.is_empty() {
                if cur_kind == 0 && in_quote {
                    cur_kind = 3;
                }
                push_span(&mut cur_spans, &norm, active_style(bold_d, italic_d, code_d, link_d));
            }
        }
        i = next_lt;
    }

    if in_pre && !pre_buf.trim().is_empty() {
        blocks.push(Block::CodeBlock {
            text: decode_html_entities(pre_buf.trim_matches('\n')),
        });
    }
    flush(&mut blocks, &mut cur_spans, &mut cur_kind, cur_level, cur_li_depth, cur_li_ord);
    blocks
}

fn parse_md_inline(input: &str) -> Vec<TextSpan> {
    let mut spans = Vec::new();
    let chars: Vec<(usize, char)> = input.char_indices().collect();
    let mut i = 0;
    let mut buf = String::new();
    while i < chars.len() {
        let (bi, ch) = chars[i];
        // Inline code: `...`
        if ch == '`' {
            if let Some(end) = input[bi + 1..].find('`') {
                push_span(&mut spans, &buf, SpanStyle::Normal);
                buf.clear();
                push_span(&mut spans, &input[bi + 1..bi + 1 + end], SpanStyle::Code);
                let target = bi + 1 + end + 1;
                while i < chars.len() && chars[i].0 < target {
                    i += 1;
                }
                continue;
            }
        }
        // Bold: **...**
        if ch == '*' && chars.get(i + 1).is_some_and(|(_, c)| *c == '*') {
            if let Some(end) = input[bi + 2..].find("**") {
                push_span(&mut spans, &buf, SpanStyle::Normal);
                buf.clear();
                push_span(&mut spans, &input[bi + 2..bi + 2 + end], SpanStyle::Bold);
                let target = bi + 2 + end + 2;
                while i < chars.len() && chars[i].0 < target {
                    i += 1;
                }
                continue;
            }
        }
        // Link: [label](url)
        if ch == '[' {
            if let Some(close_br) = input[bi + 1..].find(']') {
                let after_br = bi + 1 + close_br + 1;
                if input[after_br..].starts_with('(') {
                    if let Some(close_p) = input[after_br + 1..].find(')') {
                        push_span(&mut spans, &buf, SpanStyle::Normal);
                        buf.clear();
                        push_span(&mut spans, &input[bi + 1..bi + 1 + close_br], SpanStyle::Link);
                        let target = after_br + 1 + close_p + 1;
                        while i < chars.len() && chars[i].0 < target {
                            i += 1;
                        }
                        continue;
                    }
                }
            }
        }
        buf.push(ch);
        i += 1;
    }
    push_span(&mut spans, &buf, SpanStyle::Normal);
    trim_spans(&mut spans);
    spans
}

fn parse_markdown(input: &str) -> Vec<Block> {
    let mut blocks = Vec::new();
    let mut in_fence = false;
    let mut fence_buf = Vec::new();

    for raw_line in input.lines() {
        let trimmed_start = raw_line.trim_start();
        if trimmed_start.starts_with("```") {
            if in_fence {
                blocks.push(Block::CodeBlock {
                    text: fence_buf.join("\n"),
                });
                fence_buf.clear();
                in_fence = false;
            } else {
                in_fence = true;
            }
            continue;
        }
        if in_fence {
            fence_buf.push(raw_line.to_string());
            continue;
        }
        let t = raw_line.trim();
        if t.is_empty() {
            continue;
        }
        if t == "---" || t == "***" || t == "___" {
            blocks.push(Block::Rule);
            continue;
        }
        // Headings
        let hashes = t.bytes().take_while(|b| *b == b'#').count();
        if (1..=6).contains(&hashes) && t.as_bytes().get(hashes) == Some(&b' ') {
            blocks.push(Block::Heading {
                level: hashes as u8,
                spans: parse_md_inline(t[hashes + 1..].trim()),
            });
            continue;
        }
        // Blockquote
        if let Some(rest) = t.strip_prefix("> ") {
            blocks.push(Block::Quote {
                spans: parse_md_inline(rest),
            });
            continue;
        }
        // Unordered list
        let indent = raw_line.chars().take_while(|c| *c == ' ').count();
        let depth = (indent / 2).min(4) as u8;
        if let Some(rest) = trimmed_start
            .strip_prefix("- ")
            .or_else(|| trimmed_start.strip_prefix("* "))
            .or_else(|| trimmed_start.strip_prefix("+ "))
        {
            blocks.push(Block::ListItem {
                depth,
                ordered: None,
                spans: parse_md_inline(rest),
            });
            continue;
        }
        // Ordered list: "1. text"
        let digits = trimmed_start.bytes().take_while(|b| b.is_ascii_digit()).count();
        if digits > 0 && trimmed_start[digits..].starts_with(". ") {
            let num = trimmed_start[..digits].parse::<u32>().ok();
            blocks.push(Block::ListItem {
                depth,
                ordered: num,
                spans: parse_md_inline(&trimmed_start[digits + 2..]),
            });
            continue;
        }
        blocks.push(Block::Paragraph {
            spans: parse_md_inline(t),
        });
    }
    if in_fence && !fence_buf.is_empty() {
        blocks.push(Block::CodeBlock {
            text: fence_buf.join("\n"),
        });
    }
    blocks
}

/// Renders rich HTML/Markdown blocks inside `viewport` with clipping and scroll offset.
/// Returns total content height so the caller can clamp mouse-wheel scrolling.
#[allow(dead_code)]
pub fn render_rich_notes(
    g: &mut Gfx,
    t: &Theme,
    viewport: Rect,
    raw: &str,
    scroll: f32,
) -> f32 {
    let blocks = parse_rich_notes(raw);
    render_rich_blocks(g, t, viewport, &blocks, scroll)
}

/// Renders pre-parsed rich blocks inside `viewport` without re-parsing on every frame.
/// Returns total content height so the caller can clamp mouse-wheel scrolling.
pub fn render_rich_blocks(
    g: &mut Gfx,
    t: &Theme,
    viewport: Rect,
    blocks: &[Block],
    scroll: f32,
) -> f32 {
    if blocks.is_empty() {
        return 0.0;
    }

    let pad_x = 12.0;
    let pad_y = 10.0;
    let content_w = (viewport.w - pad_x * 2.0).max(60.0);
    let mut y = viewport.y + pad_y - scroll;
    let start_y = y;

    g.push_clip(viewport.inset(2.0));
    for (bi, block) in blocks.iter().enumerate() {
        match block {
            Block::Heading { level, spans } => {
                if bi > 0 {
                    y += 6.0;
                }
                let size = match level {
                    1 => 14.5,
                    2 => 13.0,
                    3 => 12.0,
                    _ => 11.5,
                };
                let h = g.draw_rich_spans(
                    spans,
                    viewport.x + pad_x,
                    y,
                    content_w,
                    size,
                    true,
                    t,
                    t.text,
                );
                y += h + 3.0;
                if *level <= 2 {
                    g.draw_line(
                        viewport.x + pad_x,
                        y,
                        viewport.x + pad_x + content_w,
                        y,
                        t.border.with_a(0.8),
                        1.0,
                    );
                    y += 5.0;
                } else {
                    y += 2.0;
                }
            }
            Block::Paragraph { spans } => {
                let h = g.draw_rich_spans(
                    spans,
                    viewport.x + pad_x,
                    y,
                    content_w,
                    11.2,
                    false,
                    t,
                    t.text_muted,
                );
                y += h + 6.0;
            }
            Block::ListItem {
                depth,
                ordered,
                spans,
            } => {
                let indent = *depth as f32 * 14.0;
                let lx = viewport.x + pad_x + indent;
                if let Some(num) = ordered {
                    g.text_v(
                        &format!("{num}."),
                        Rect::new(lx, y, 18.0, 17.0),
                        10.5,
                        2,
                        true,
                        0,
                        1,
                        t.accent,
                    );
                } else {
                    let dot_r = if *depth == 0 { 2.3 } else { 1.9 };
                    let dot_c = if *depth == 0 { t.accent } else { t.text_dim };
                    g.fill_circle(lx + 6.0, y + 7.5, dot_r, dot_c);
                }
                let text_off = if ordered.is_some() { 20.0 } else { 14.0 };
                let h = g.draw_rich_spans(
                    spans,
                    lx + text_off,
                    y,
                    (content_w - indent - text_off).max(40.0),
                    11.2,
                    false,
                    t,
                    t.text_muted,
                );
                y += h + 4.0;
            }
            Block::Quote { spans } => {
                let qx = viewport.x + pad_x;
                let h = g.draw_rich_spans(
                    spans,
                    qx + 12.0,
                    y + 3.0,
                    (content_w - 16.0).max(40.0),
                    11.0,
                    false,
                    t,
                    t.text_dim,
                );
                let bh = (h + 6.0).max(20.0);
                g.fill_round(Rect::new(qx, y, 3.0, bh), 1.5, t.accent.with_a(0.65));
                y += bh + 6.0;
            }
            Block::CodeBlock { text } => {
                let cx = viewport.x + pad_x;
                let meas_h = g.measure_mono_wrap_height(text, (content_w - 16.0).max(40.0), 10.5);
                let bh = (meas_h + 12.0).max(26.0);
                let cr = Rect::new(cx, y, content_w, bh);
                g.fill_round(cr, 6.0, t.bg_surface_2);
                g.stroke_round(cr.inset(0.5), 6.0, t.border, 1.0);
                g.text_wrap(
                    text,
                    Rect::new(cr.x + 8.0, cr.y + 6.0, (cr.w - 16.0).max(20.0), meas_h + 2.0),
                    10.5,
                    0,
                    true,
                    0,
                    1,
                    t.text,
                );
                y += bh + 6.0;
            }
            Block::Rule => {
                y += 3.0;
                g.draw_line(
                    viewport.x + pad_x,
                    y,
                    viewport.x + pad_x + content_w,
                    y,
                    t.border_strong,
                    1.0,
                );
                y += 7.0;
            }
        }
    }
    g.pop_clip();

    let total_h = (y - start_y) + pad_y * 2.0;
    // Draw a subtle vertical scrollbar indicator when content overflows
    if total_h > viewport.h + 1.0 {
        let track_h = (viewport.h - 12.0).max(20.0);
        let thumb_h = (track_h * (viewport.h / total_h)).clamp(18.0, track_h);
        let max_s = (total_h - viewport.h).max(1.0);
        let frac = (scroll / max_s).clamp(0.0, 1.0);
        let thumb_y = viewport.y + 6.0 + frac * (track_h - thumb_h);
        g.fill_round(
            Rect::new(viewport.x + viewport.w - 6.0, thumb_y, 3.0, thumb_h),
            1.5,
            t.border_strong,
        );
    }
    total_h
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_html_blocks_and_inline_styles() {
        let html = "<h2>更新内容 (v1.3.1)</h2><script>bad()</script><p>修复 <strong>HTML</strong> 与 <code>&lt;OTA&gt;</code> 显示，查看 <a href='https://example.com'>说明</a></p><ul><li>第一项</li><li>第二项 &amp; <b>加粗</b></li></ul><pre><code>sha256sum file</code></pre>";
        let blocks = parse_rich_notes(html);
        assert_eq!(
            blocks[0],
            Block::Heading {
                level: 2,
                spans: vec![TextSpan {
                    text: "更新内容 (v1.3.1)".into(),
                    style: SpanStyle::Normal
                }]
            }
        );
        assert!(matches!(&blocks[1], Block::Paragraph { spans } if spans.iter().any(|s| s.style == SpanStyle::Bold && s.text == "HTML") && spans.iter().any(|s| s.style == SpanStyle::Code && s.text == "<OTA>") && spans.iter().any(|s| s.style == SpanStyle::Link && s.text == "说明")));
        assert!(matches!(&blocks[2], Block::ListItem { depth: 0, ordered: None, .. }));
        assert!(matches!(&blocks[3], Block::ListItem { depth: 0, ordered: None, spans } if spans.iter().any(|s| s.style == SpanStyle::Bold && s.text == "加粗")));
        assert_eq!(
            blocks[4],
            Block::CodeBlock {
                text: "sha256sum file".into()
            }
        );
    }

    #[test]
    fn parses_markdown_headings_lists_and_code() {
        let md = "### Changed\n- 支持 **增量补丁** 和 `qbsdiff`\n- 详见 [Release](https://example.com)\n```\ncargo test\n```";
        let blocks = parse_rich_notes(md);
        assert!(matches!(&blocks[0], Block::Heading { level: 3, .. }));
        assert!(matches!(&blocks[1], Block::ListItem { depth: 0, ordered: None, spans } if spans.iter().any(|s| s.style == SpanStyle::Bold && s.text == "增量补丁") && spans.iter().any(|s| s.style == SpanStyle::Code && s.text == "qbsdiff")));
        assert!(matches!(&blocks[2], Block::ListItem { spans, .. } if spans.iter().any(|s| s.style == SpanStyle::Link && s.text == "Release")));
        assert_eq!(
            blocks[3],
            Block::CodeBlock {
                text: "cargo test".into()
            }
        );
    }
}
