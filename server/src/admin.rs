//! Admins, bans and the whitelist.
//!
//! Players are recognised by *identifiers*, as on FiveM: `ip:203.0.113.5`
//! and `name:benni` (names in lower case). A ban or whitelist entry names one
//! identifier. Bans and the whitelist live in JSON files in `data_dir`
//! (`bans.json`, `whitelist.json`) and survive restarts.
//!
//! Note: names can be chosen freely and IPs can be shared or change, so
//! these identifiers are a practical guard, not a proof of identity (there
//! are no accounts yet).

use serde::{Deserialize, Serialize};
use std::fs;
use std::net::IpAddr;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

pub fn unix_now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_secs())
        .unwrap_or(0)
}

/// The identifiers of a player.
pub fn identifiers(ip: IpAddr, name: &str) -> Vec<String> {
    vec![format!("ip:{ip}"), format!("name:{}", name.to_lowercase())]
}

/// Checks and normalises an identifier typed by an admin ("ip:1.2.3.4",
/// "name:Benni" → "name:benni").
pub fn normalize(id: &str) -> Option<String> {
    let id = id.trim();
    if let Some(ip) = id.strip_prefix("ip:") {
        return ip.parse::<IpAddr>().ok().map(|ip| format!("ip:{ip}"));
    }
    if let Some(n) = id.strip_prefix("account:") {
        return n
            .parse::<u32>()
            .ok()
            .filter(|&n| n > 0)
            .map(|n| format!("account:{n}"));
    }
    if let Some(name) = id.strip_prefix("name:") {
        let name = name.trim();
        return ngm_protocol::is_valid_name(name).then(|| format!("name:{}", name.to_lowercase()));
    }
    None
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Ban {
    /// Every identifier of the banned player (a match on any one keeps them out).
    pub identifiers: Vec<String>,
    /// Player name when banned (for the list).
    #[serde(default)]
    pub name: String,
    pub reason: String,
    /// Unix seconds; 0 = permanent.
    #[serde(default)]
    pub until: u64,
    #[serde(default)]
    pub by: String,
    #[serde(default)]
    pub at: u64,
}

impl Ban {
    pub fn active(&self, now: u64) -> bool {
        self.until == 0 || self.until > now
    }

    /// "permanently" or "for 2 h 5 min".
    pub fn remaining(&self, now: u64) -> String {
        if self.until == 0 {
            return "permanently".into();
        }
        let s = self.until.saturating_sub(now);
        let (d, h, m) = (s / 86_400, s % 86_400 / 3600, (s % 3600).div_ceil(60));
        let m = if m == 60 { 59 } else { m };
        match (d, h) {
            (0, 0) => format!("for {m} min"),
            (0, h) => format!("for {h} h {m} min"),
            (d, h) => format!("for {d} d {h} h"),
        }
    }
}

/// A JSON list kept in a file.
fn load<T: for<'de> Deserialize<'de>>(path: &Path) -> Vec<T> {
    match fs::read_to_string(path) {
        Ok(text) => serde_json::from_str(&text).unwrap_or_else(|e| {
            tracing::error!(file = %path.display(), "cannot read: {e} – starting with an empty list");
            vec![]
        }),
        Err(_) => vec![],
    }
}

fn save<T: Serialize>(path: &Path, list: &[T]) {
    if let Some(dir) = path.parent() {
        let _ = fs::create_dir_all(dir);
    }
    let tmp = path.with_extension("json.tmp");
    let ok = serde_json::to_string_pretty(list)
        .ok()
        .and_then(|t| fs::write(&tmp, t).ok())
        .and_then(|_| fs::rename(&tmp, path).ok());
    if ok.is_none() {
        tracing::error!(file = %path.display(), "cannot save (is data_dir writable?)");
    }
}

pub struct BanList {
    path: PathBuf,
    bans: Vec<Ban>,
}

impl BanList {
    pub fn load(path: PathBuf) -> BanList {
        let bans = load(&path);
        BanList { path, bans }
    }

    /// The active ban that matches one of the identifiers.
    pub fn find(&self, ids: &[String], now: u64) -> Option<&Ban> {
        self.bans
            .iter()
            .find(|b| b.active(now) && b.identifiers.iter().any(|i| ids.contains(i)))
    }

    pub fn add(&mut self, ban: Ban) {
        self.bans
            .retain(|b| !b.identifiers.iter().any(|i| ban.identifiers.contains(i)));
        self.bans.push(ban);
        self.save();
    }

    /// Removes by identifier or by list number ("#2" / "2"). Returns what was removed.
    pub fn remove(&mut self, what: &str, now: u64) -> Option<Ban> {
        let what = what.trim();
        let idx = if let Ok(n) = what.trim_start_matches('#').parse::<usize>() {
            let active: Vec<usize> = (0..self.bans.len())
                .filter(|&i| self.bans[i].active(now))
                .collect();
            n.checked_sub(1).and_then(|n| active.get(n).copied())
        } else {
            let id = normalize(what)?;
            self.bans.iter().position(|b| b.identifiers.contains(&id))
        }?;
        let b = self.bans.remove(idx);
        self.save();
        Some(b)
    }

    /// Active bans, numbered from 1.
    pub fn list(&self, now: u64) -> Vec<&Ban> {
        self.bans.iter().filter(|b| b.active(now)).collect()
    }

    fn save(&mut self) {
        let now = unix_now();
        self.bans.retain(|b| b.active(now)); // expired ones go
        save(&self.path, &self.bans);
    }
}

pub struct Whitelist {
    path: PathBuf,
    ids: Vec<String>,
}

impl Whitelist {
    pub fn load(path: PathBuf) -> Whitelist {
        let ids = load::<String>(&path)
            .into_iter()
            .filter_map(|i| normalize(&i))
            .collect();
        Whitelist { path, ids }
    }

    pub fn allows(&self, ids: &[String]) -> bool {
        ids.iter().any(|i| self.ids.contains(i))
    }

    pub fn add(&mut self, id: &str) -> Option<String> {
        let id = normalize(id)?;
        if !self.ids.contains(&id) {
            self.ids.push(id.clone());
            save(&self.path, &self.ids);
        }
        Some(id)
    }

    pub fn remove(&mut self, id: &str) -> Option<String> {
        let id = normalize(id)?;
        let before = self.ids.len();
        self.ids.retain(|i| *i != id);
        (self.ids.len() != before).then(|| {
            save(&self.path, &self.ids);
            id
        })
    }

    pub fn list(&self) -> &[String] {
        &self.ids
    }
}

/// "30m", "2h", "7d", "90" (minutes), "perm"/"0" → seconds (0 = permanent).
pub fn parse_duration(s: &str) -> Option<u64> {
    let s = s.trim().to_ascii_lowercase();
    if s == "perm" || s == "permanent" || s == "0" {
        return Some(0);
    }
    let (num, unit) = match s.char_indices().find(|(_, c)| !c.is_ascii_digit()) {
        Some((i, _)) => (&s[..i], &s[i..]),
        None => (s.as_str(), "m"),
    };
    let n: u64 = num.parse().ok().filter(|&n| n > 0)?;
    let mul = match unit {
        "m" | "min" => 60,
        "h" => 3600,
        "d" => 86_400,
        "w" => 604_800,
        _ => return None,
    };
    n.checked_mul(mul)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tmp(tag: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("ngm-admin-{tag}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&d);
        d
    }

    #[test]
    fn identifiers_and_durations() {
        let ip: IpAddr = "10.0.0.5".parse().unwrap();
        assert_eq!(identifiers(ip, "Benni"), ["ip:10.0.0.5", "name:benni"]);
        assert_eq!(normalize("name:Benni").as_deref(), Some("name:benni"));
        assert_eq!(normalize(" ip:::1 ").as_deref(), Some("ip:::1"));
        assert_eq!(normalize("ip:999.1.1.1"), None);
        assert_eq!(normalize("steam:123"), None);
        assert_eq!(normalize("account:12").as_deref(), Some("account:12"));
        assert_eq!(normalize("account:0"), None);
        assert_eq!(parse_duration("30m"), Some(1800));
        assert_eq!(parse_duration("2h"), Some(7200));
        assert_eq!(parse_duration("7d"), Some(604_800));
        assert_eq!(parse_duration("90"), Some(5400));
        assert_eq!(parse_duration("perm"), Some(0));
        assert_eq!(parse_duration("x"), None);
        assert_eq!(parse_duration("-5m"), None);
        let b = Ban {
            identifiers: vec!["ip:1.2.3.4".into()],
            name: "x".into(),
            reason: "r".into(),
            until: 1000 + 2 * 3600 + 5 * 60,
            by: String::new(),
            at: 0,
        };
        assert_eq!(b.remaining(1000), "for 2 h 5 min");
        assert!(b.active(1000) && !b.active(10_000));
    }

    #[test]
    fn bans_and_whitelist_survive_a_restart() {
        let d = tmp("persist");
        let ids = identifiers("10.0.0.5".parse().unwrap(), "Benni");
        let mut bans = BanList::load(d.join("bans.json"));
        bans.add(Ban {
            identifiers: vec!["name:benni".into(), "ip:10.0.0.9".into()],
            name: "Benni".into(),
            reason: "cheating".into(),
            until: 0,
            by: "console".into(),
            at: 1,
        });
        let bans = BanList::load(d.join("bans.json"));
        assert_eq!(bans.find(&ids, unix_now()).unwrap().reason, "cheating");
        // the same player from another address, under the banned name
        assert!(bans
            .find(
                &identifiers("10.0.0.9".parse().unwrap(), "Other"),
                unix_now()
            )
            .is_some());
        let mut bans = bans;
        assert!(
            bans.remove("ip:10.0.0.9", unix_now()).is_some(),
            "any identifier lifts the whole ban"
        );
        assert!(BanList::load(d.join("bans.json"))
            .find(&ids, unix_now())
            .is_none());

        let mut wl = Whitelist::load(d.join("whitelist.json"));
        assert!(!wl.allows(&ids));
        assert_eq!(wl.add("name:BENNI").as_deref(), Some("name:benni"));
        assert!(wl.add("nonsense").is_none());
        let wl2 = Whitelist::load(d.join("whitelist.json"));
        assert!(wl2.allows(&ids));
        assert!(wl.remove("name:benni").is_some());
        assert!(!Whitelist::load(d.join("whitelist.json")).allows(&ids));
        fs::remove_dir_all(d).unwrap();
    }
}
