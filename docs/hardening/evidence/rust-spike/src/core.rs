// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
pub const MAX_BYTES: usize = 64 * 1024;
const MAX_DEPTH: usize = 32;
pub const MALFORMED: i32 = 1;
pub const LIMIT: i32 = 2;

pub fn policy(mask: u32, trustworthy: bool) -> u32 {
    if !trustworthy {
        return 0;
    }
    let video = u32::from(mask & (0x10 | 0x20) == 0);
    let listening = u32::from(mask & 0x100 == 0);
    video | (listening << 1)
}

pub fn validate(bytes: &[u8]) -> i32 {
    if bytes.len() > MAX_BYTES {
        return LIMIT;
    }
    if std::str::from_utf8(bytes).is_err() {
        return MALFORMED;
    }
    let mut parser = Parser(bytes);
    match parser.value(0) {
        Err(status) => status,
        Ok(()) if parser.whitespace().is_none() => 0,
        Ok(()) => MALFORMED,
    }
}

type Parse = Result<(), i32>;

struct Parser<'a>(&'a [u8]);

impl Parser<'_> {
    fn take(&mut self, token: &[u8]) -> bool {
        if let Some(rest) = self.0.strip_prefix(token) {
            self.0 = rest;
            true
        } else {
            false
        }
    }

    fn next(&mut self) -> Option<u8> {
        let (&byte, rest) = self.0.split_first()?;
        self.0 = rest;
        Some(byte)
    }

    fn whitespace(&mut self) -> Option<u8> {
        while matches!(self.0.first(), Some(b' ' | b'\t' | b'\r' | b'\n')) {
            self.next();
        }
        self.0.first().copied()
    }

    fn value(&mut self, depth: usize) -> Parse {
        match self.whitespace() {
            Some(b'{') => self.compound(depth, true),
            Some(b'[') => self.compound(depth, false),
            Some(b'"') => self.string(),
            Some(b'-' | b'0'..=b'9') => self.number(),
            Some(b't') if self.take(b"true") => Ok(()),
            Some(b'f') if self.take(b"false") => Ok(()),
            Some(b'n') if self.take(b"null") => Ok(()),
            _ => Err(MALFORMED),
        }
    }

    fn compound(&mut self, depth: usize, object: bool) -> Parse {
        if depth == MAX_DEPTH {
            return Err(LIMIT);
        }
        self.next();
        let close = if object { b"}" } else { b"]" };
        self.whitespace();
        if self.take(close) {
            return Ok(());
        }
        loop {
            if object {
                self.whitespace();
                self.string()?;
                self.whitespace();
                if !self.take(b":") {
                    return Err(MALFORMED);
                }
            }
            self.value(depth + 1)?;
            self.whitespace();
            if self.take(close) {
                return Ok(());
            }
            if !self.take(b",") {
                return Err(MALFORMED);
            }
        }
    }

    fn string(&mut self) -> Parse {
        if !self.take(b"\"") {
            return Err(MALFORMED);
        }
        loop {
            match self.next() {
                Some(b'"') => return Ok(()),
                Some(b'\\') => match self.next() {
                    Some(b'"' | b'\\' | b'/' | b'b' | b'f' | b'n' | b'r' | b't') => {}
                    Some(b'u') => match self.hex4()? {
                        0xd800..=0xdbff => {
                            if !self.take(b"\\u") || !matches!(self.hex4()?, 0xdc00..=0xdfff) {
                                return Err(MALFORMED);
                            }
                        }
                        0xdc00..=0xdfff => return Err(MALFORMED),
                        _ => {}
                    },
                    _ => return Err(MALFORMED),
                },
                Some(0..=31) | None => return Err(MALFORMED),
                _ => {}
            }
        }
    }

    fn hex4(&mut self) -> Result<u16, i32> {
        let mut value = 0;
        for _ in 0..4 {
            let digit = self.next().and_then(|b| char::from(b).to_digit(16));
            value = (value << 4) | digit.ok_or(MALFORMED)? as u16;
        }
        Ok(value)
    }

    fn digits(&mut self) -> bool {
        let start = self.0.len();
        while matches!(self.0.first(), Some(b'0'..=b'9')) {
            self.next();
        }
        self.0.len() != start
    }

    fn number(&mut self) -> Parse {
        self.take(b"-");
        if !self.take(b"0") && !self.digits() {
            return Err(MALFORMED);
        }
        if self.take(b".") && !self.digits() {
            return Err(MALFORMED);
        }
        if self.take(b"e") || self.take(b"E") {
            if !self.take(b"+") {
                self.take(b"-");
            }
            if !self.digits() {
                return Err(MALFORMED);
            }
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn json_grammar() {
        for input in [
            r#"{"x":[-0.2e+2,true,null,"\uD83D\uDE00"]}"#,
            "\"é\"",
            " [] ",
        ] {
            assert_eq!(validate(input.as_bytes()), 0, "{input:?}");
        }
        for input in [
            "",
            " ",
            "01",
            "1e",
            "0.",
            "-",
            "[1,]",
            "{\"x\" 1}",
            "{\"x\":1,}",
            "\"\\uD800\"",
            "\"\\uDE00\"",
            "\"\\uD800\\u0000\"",
            "\"\\q\"",
            "[]\0",
            "[] []",
        ] {
            assert_eq!(validate(input.as_bytes()), MALFORMED, "{input:?}");
        }
        assert_eq!(validate(b"\"\xff\""), MALFORMED);
    }

    #[test]
    fn bounds() {
        for (depth, status) in [(32, 0), (33, LIMIT)] {
            let input = "[".repeat(depth) + &"]".repeat(depth);
            assert_eq!(validate(input.as_bytes()), status);
        }
        let input = " ".repeat(MAX_BYTES - 2) + "[]";
        assert_eq!(validate(input.as_bytes()), 0);
        assert_eq!(validate((input + " ").as_bytes()), LIMIT);
    }
}
