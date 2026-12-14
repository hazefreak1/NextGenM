//! Script values on the wire: the arguments of `Message::Event`.
//!
//! A small self-describing format, shared with the C client
//! (`client/core/src/ngm_value.c`):
//!
//! | tag | value | body |
//! |---|---|---|
//! | 0 | nil | – |
//! | 1 | false | – |
//! | 2 | true | – |
//! | 3 | integer | `i32` |
//! | 4 | number | `f64` |
//! | 5 | string | `u16` length + UTF-8 |
//! | 6 | array | `u16` count + values |
//! | 7 | map | `u16` count + (key, value) pairs |
//!
//! Event arguments are one array. Nesting is limited to [`MAX_DEPTH`].

use crate::{DecodeError, EncodeError, Reader, Writer, MAX_EVENT_ARGS};

pub const MAX_DEPTH: usize = 16;

#[derive(Debug, Clone, PartialEq)]
pub enum Value {
    Nil,
    Bool(bool),
    Int(i32),
    Num(f64),
    Str(String),
    Array(Vec<Value>),
    Map(Vec<(Value, Value)>),
}

pub mod tag {
    pub const NIL: u8 = 0;
    pub const FALSE: u8 = 1;
    pub const TRUE: u8 = 2;
    pub const INT: u8 = 3;
    pub const NUM: u8 = 4;
    pub const STR: u8 = 5;
    pub const ARRAY: u8 = 6;
    pub const MAP: u8 = 7;
}

impl Value {
    /// The value as text, if it is a string or number.
    pub fn as_str_lossy(&self) -> Option<String> {
        match self {
            Value::Str(s) => Some(s.clone()),
            Value::Int(i) => Some(i.to_string()),
            Value::Num(n) => Some(n.to_string()),
            _ => None,
        }
    }

    pub fn as_f64(&self) -> Option<f64> {
        match self {
            Value::Int(i) => Some(f64::from(*i)),
            Value::Num(n) => Some(*n),
            _ => None,
        }
    }
}

fn write(w: &mut Writer, v: &Value, depth: usize) -> Result<(), EncodeError> {
    if depth > MAX_DEPTH {
        return Err(EncodeError::TooLarge);
    }
    match v {
        Value::Nil => w.u8(tag::NIL),
        Value::Bool(false) => w.u8(tag::FALSE),
        Value::Bool(true) => w.u8(tag::TRUE),
        Value::Int(i) => {
            w.u8(tag::INT);
            w.u32(*i as u32);
        }
        Value::Num(n) => {
            w.u8(tag::NUM);
            w.u64(n.to_bits());
        }
        Value::Str(s) => {
            w.u8(tag::STR);
            let n = u16::try_from(s.len()).map_err(|_| EncodeError::StringTooLong)?;
            w.u16(n);
            w.0.extend_from_slice(s.as_bytes());
        }
        Value::Array(items) => {
            w.u8(tag::ARRAY);
            w.u16(u16::try_from(items.len()).map_err(|_| EncodeError::TooManyEntries)?);
            for i in items {
                write(w, i, depth + 1)?;
            }
        }
        Value::Map(pairs) => {
            w.u8(tag::MAP);
            w.u16(u16::try_from(pairs.len()).map_err(|_| EncodeError::TooManyEntries)?);
            for (k, v) in pairs {
                write(w, k, depth + 1)?;
                write(w, v, depth + 1)?;
            }
        }
    }
    if w.0.len() > MAX_EVENT_ARGS {
        return Err(EncodeError::TooLarge);
    }
    Ok(())
}

fn read(r: &mut Reader, depth: usize) -> Result<Value, DecodeError> {
    if depth > MAX_DEPTH {
        return Err(DecodeError::BadValue);
    }
    Ok(match r.u8()? {
        tag::NIL => Value::Nil,
        tag::FALSE => Value::Bool(false),
        tag::TRUE => Value::Bool(true),
        tag::INT => Value::Int(r.u32()? as i32),
        tag::NUM => Value::Num(f64::from_bits(r.u64()?)),
        tag::STR => {
            let n = r.u16()? as usize;
            let b = r.take(n)?;
            Value::Str(String::from_utf8(b.to_vec()).map_err(|_| DecodeError::BadString)?)
        }
        tag::ARRAY => {
            let n = r.u16()? as usize;
            let mut v = Vec::with_capacity(n.min(256));
            for _ in 0..n {
                v.push(read(r, depth + 1)?);
            }
            Value::Array(v)
        }
        tag::MAP => {
            let n = r.u16()? as usize;
            let mut v = Vec::with_capacity(n.min(256));
            for _ in 0..n {
                let k = read(r, depth + 1)?;
                v.push((k, read(r, depth + 1)?));
            }
            Value::Map(v)
        }
        _ => return Err(DecodeError::BadValue),
    })
}

/// Encodes event arguments (as one array).
pub fn encode_args(args: &[Value]) -> Result<Vec<u8>, EncodeError> {
    let mut w = Writer(Vec::with_capacity(16));
    write(&mut w, &Value::Array(args.to_vec()), 0)?;
    Ok(w.0)
}

/// Decodes event arguments. An empty block means no arguments.
pub fn decode_args(buf: &[u8]) -> Result<Vec<Value>, DecodeError> {
    if buf.is_empty() {
        return Ok(vec![]);
    }
    let mut r = Reader { buf, pos: 0 };
    let v = read(&mut r, 0)?;
    if r.pos != buf.len() {
        return Err(DecodeError::TrailingBytes);
    }
    match v {
        Value::Array(a) => Ok(a),
        _ => Err(DecodeError::BadValue),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn roundtrip() {
        let args = vec![
            Value::Nil,
            Value::Bool(true),
            Value::Bool(false),
            Value::Int(-7),
            Value::Num(1.5),
            Value::Str("Hallo äöü".into()),
            Value::Array(vec![Value::Int(1), Value::Int(2)]),
            Value::Map(vec![(Value::Str("x".into()), Value::Num(-2.25))]),
        ];
        let b = encode_args(&args).unwrap();
        assert_eq!(decode_args(&b).unwrap(), args);
        for len in 0..b.len() {
            if len > 0 {
                assert!(decode_args(&b[..len]).is_err(), "len {len}");
            }
        }
    }

    #[test]
    fn wire_layout_is_stable() {
        // Same bytes in the C test (client/core/tests/test_core.c).
        let b = encode_args(&[Value::Int(5), Value::Str("hi".into()), Value::Bool(true)]).unwrap();
        assert_eq!(b, [6, 3, 0, 3, 5, 0, 0, 0, 5, 2, 0, b'h', b'i', 2]);
    }

    #[test]
    fn limits() {
        let mut v = Value::Nil;
        for _ in 0..40 {
            v = Value::Array(vec![v]);
        }
        assert!(encode_args(&[v]).is_err());
        let mut deep = vec![];
        for _ in 0..40 {
            deep.extend_from_slice(&[6, 1, 0]);
        }
        assert_eq!(decode_args(&deep), Err(DecodeError::BadValue));
        assert!(encode_args(&[Value::Str("x".repeat(2000))]).is_err());
        assert_eq!(decode_args(&[]).unwrap(), vec![]);
    }
}
