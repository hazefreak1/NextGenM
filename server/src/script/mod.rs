//! Server scripting, in the style of FiveM (only on "modded" servers).
//!
//! A *resource* is a folder in `resources_dir` with an `fxmanifest.lua`:
//!
//! ```lua
//! fx_version 'cerulean'
//! server_script 'server.lua'        -- runs on the server
//! client_script 'client.lua'        -- downloaded by clients
//! files { 'data/*.json', 'img/**' } -- downloaded by clients
//! ```
//!
//! Every resource runs in its own Lua 5.4 state with the runtime from
//! `prelude.lua` (events, threads, commands) and the natives below. Natives
//! never touch the lobby directly: they read a [`World`] copy and queue
//! [`Action`]s, which the lobby carries out after the script returns.
//! The full API is documented in `docs/SCRIPTING.md`.

use mlua::{
    Function, HookTriggers, Lua, LuaOptions, LuaSerdeExt, MultiValue, RegistryKey, StdLib, Table,
    Value as LuaValue, VmState,
};
use ngm_protocol::value::Value;
use ngm_protocol::PlayerState;
use std::collections::{BTreeMap, HashMap};
use std::fs;
use std::path::{Component, Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

const PRELUDE: &str = include_str!("prelude.lua");
const MANIFEST_RUNTIME: &str = include_str!("manifest.lua");

/// A script call running longer than this is stopped (endless loops).
pub const CALL_BUDGET: Duration = Duration::from_secs(2);
/// Largest single file a resource may give to clients.
pub const MAX_CLIENT_FILE: u64 = 64 * 1024 * 1024;
/// Memory one resource's Lua state may use.
pub const MEMORY_LIMIT: usize = 256 * 1024 * 1024;

/// What scripts can see of a player.
#[derive(Debug, Clone, Default)]
pub struct PlayerView {
    pub admin: bool,
    /// 0 = no accounts on this server
    pub account_id: u32,
    pub identifiers: Vec<String>,
    pub name: String,
    pub platform: String,
    pub ip: String,
    pub state: Option<PlayerState>,
    pub model: u64,
}

/// What scripts can see of the server (copied in before every call).
#[derive(Debug, Clone, Default)]
pub struct World {
    pub players: BTreeMap<u16, PlayerView>,
    pub server_name: String,
    pub max_players: u16,
}

/// Something a script asked for; the lobby carries it out.
#[derive(Debug, Clone, PartialEq)]
pub enum Action {
    /// target: player id, -1 = everyone.
    Notice {
        target: i64,
        text: String,
    },
    Chat {
        target: i64,
        author: String,
        text: String,
    },
    ClientEvent {
        target: i64,
        name: String,
        args: Vec<Value>,
    },
    /// TriggerEvent: runs in all resources after the current call.
    LocalEvent {
        name: String,
        source: u16,
        args: Vec<Value>,
    },
    Drop {
        player: u16,
        reason: String,
    },
    SetModel {
        player: u16,
        model: u64,
    },
    /// BanPlayer: seconds 0 = permanent.
    Ban {
        player: u16,
        seconds: u64,
        reason: String,
    },
    /// ExecuteCommand: a console line.
    Command {
        line: String,
    },
}

/// A file clients download.
#[derive(Debug, Clone)]
pub struct ClientFile {
    pub resource: String,
    pub path: String,
    /// A shared or client script: clients run it (in this order).
    pub script: bool,
    pub data: Arc<Vec<u8>>,
}

#[derive(Default)]
struct Shared {
    world: World,
    actions: Vec<Action>,
    /// command name -> (resource, restricted)
    commands: HashMap<String, (String, bool)>,
    deadline: Option<Instant>,
    /// (resource, export name) -> the function in that resource's state
    exports: HashMap<(String, String), (Lua, Arc<RegistryKey>)>,
    /// resource -> its key/value store (SetResourceKvp)
    kvp: HashMap<String, serde_json::Map<String, serde_json::Value>>,
}

struct Resource {
    name: String,
    lua: Lua,
    client_files: Vec<ClientFile>,
    /// Sizes and change times of its files, for hot reload.
    fingerprint: u64,
}

pub struct ScriptHost {
    dir: PathBuf,
    data_dir: PathBuf,
    convars: Arc<BTreeMap<String, String>>,
    shared: Arc<Mutex<Shared>>,
    running: Vec<Resource>,
    started_at: Instant,
}

pub fn is_valid_resource_name(n: &str) -> bool {
    !n.is_empty()
        && n.len() <= 64
        && n.chars()
            .all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_')
}

/// A relative path inside a resource: no "..", no absolute paths.
fn safe_relative(p: &str) -> Option<PathBuf> {
    let path = Path::new(p);
    if p.is_empty() || p.len() > 200 || p.contains('\\') {
        return None;
    }
    let mut out = PathBuf::new();
    for c in path.components() {
        match c {
            Component::Normal(s) => out.push(s),
            Component::CurDir => {}
            _ => return None,
        }
    }
    (!out.as_os_str().is_empty()).then_some(out)
}

/// `*` = any characters except '/', `**` = any characters, `?` = one character.
pub fn glob_match(pattern: &str, path: &str) -> bool {
    fn m(p: &[u8], s: &[u8]) -> bool {
        match p.first() {
            None => s.is_empty(),
            Some(b'*') if p.get(1) == Some(&b'*') => {
                let rest = if p.get(2) == Some(&b'/') {
                    &p[3..]
                } else {
                    &p[2..]
                };
                (0..=s.len()).any(|i| m(rest, &s[i..]))
                    || (p.get(2) == Some(&b'/') && m(&p[2..], s))
            }
            Some(b'*') => {
                let mut i = 0;
                loop {
                    if m(&p[1..], &s[i..]) {
                        return true;
                    }
                    if i >= s.len() || s[i] == b'/' {
                        return false;
                    }
                    i += 1;
                }
            }
            Some(b'?') => !s.is_empty() && s[0] != b'/' && m(&p[1..], &s[1..]),
            Some(c) => s.first() == Some(c) && m(&p[1..], &s[1..]),
        }
    }
    m(pattern.as_bytes(), path.as_bytes())
}

/// Sizes and change times of all files of a resource folder (hot reload).
fn fingerprint(root: &Path) -> u64 {
    use std::hash::{Hash, Hasher};
    let mut all = vec![];
    walk(root, "", &mut all);
    let mut h = std::collections::hash_map::DefaultHasher::new();
    for f in &all {
        f.hash(&mut h);
        if let Ok(m) = fs::metadata(root.join(f)) {
            m.len().hash(&mut h);
            if let Ok(t) = m.modified() {
                t.hash(&mut h);
            }
        }
    }
    h.finish()
}

fn walk(dir: &Path, prefix: &str, out: &mut Vec<String>) {
    let Ok(rd) = fs::read_dir(dir) else { return };
    let mut entries: Vec<_> = rd.flatten().collect();
    entries.sort_by_key(|e| e.file_name());
    for e in entries {
        let name = e.file_name().to_string_lossy().to_string();
        if name.starts_with('.') {
            continue;
        }
        let rel = if prefix.is_empty() {
            name.clone()
        } else {
            format!("{prefix}/{name}")
        };
        match e.file_type() {
            Ok(t) if t.is_dir() => walk(&e.path(), &rel, out),
            Ok(t) if t.is_file() => out.push(rel),
            _ => {}
        }
    }
}

/// Files of a resource matching a manifest entry (plain path or glob).
fn expand(root: &Path, all: &[String], pattern: &str) -> Vec<String> {
    let pattern = pattern.trim_start_matches("./");
    if pattern.contains(['*', '?']) {
        all.iter()
            .filter(|p| glob_match(pattern, p))
            .cloned()
            .collect()
    } else if safe_relative(pattern).is_some_and(|r| root.join(r).is_file()) {
        vec![pattern.to_string()]
    } else {
        vec![]
    }
}

#[derive(Debug, Default)]
pub struct Manifest {
    pub server: Vec<String>,
    pub client: Vec<String>,
    pub shared: Vec<String>,
    pub files: Vec<String>,
    pub meta: BTreeMap<String, String>,
}

fn strings(t: &Table, key: &str) -> mlua::Result<Vec<String>> {
    let list: Table = t.get(key)?;
    list.sequence_values::<String>().collect()
}

/// Reads `fxmanifest.lua` (or the older `__resource.lua`) of a resource folder.
pub fn read_manifest(root: &Path) -> Result<Manifest, String> {
    let file = ["fxmanifest.lua", "__resource.lua"]
        .iter()
        .map(|f| root.join(f))
        .find(|p| p.is_file())
        .ok_or("no fxmanifest.lua")?;
    let src = fs::read_to_string(&file).map_err(|e| format!("{}: {e}", file.display()))?;
    let lua = Lua::new_with(StdLib::STRING | StdLib::TABLE, LuaOptions::default())
        .map_err(|e| e.to_string())?;
    let run = || -> mlua::Result<Manifest> {
        lua.load(MANIFEST_RUNTIME).set_name("=manifest").exec()?;
        lua.load(&src).set_name("=fxmanifest.lua").exec()?;
        let m: Table = lua.globals().raw_get("__ngm_manifest")?;
        let meta: Table = m.get("meta")?;
        Ok(Manifest {
            server: strings(&m, "server")?,
            client: strings(&m, "client")?,
            shared: strings(&m, "shared")?,
            files: strings(&m, "files")?,
            meta: meta
                .pairs::<String, String>()
                .collect::<mlua::Result<_>>()?,
        })
    };
    run().map_err(|e| format!("fxmanifest.lua: {e}"))
}

// ---------------------------------------------------------------- values

fn to_value(v: &LuaValue, depth: usize) -> Value {
    if depth > ngm_protocol::value::MAX_DEPTH {
        return Value::Nil;
    }
    match v {
        LuaValue::Nil => Value::Nil,
        LuaValue::Boolean(b) => Value::Bool(*b),
        LuaValue::Integer(i) => match i32::try_from(*i) {
            Ok(i) => Value::Int(i),
            Err(_) => Value::Num(*i as f64),
        },
        LuaValue::Number(n) => Value::Num(*n),
        LuaValue::String(s) => Value::Str(s.to_string_lossy().to_string()),
        LuaValue::Table(t) => {
            let len = t.raw_len();
            let pairs: Vec<(LuaValue, LuaValue)> = t.clone().pairs().flatten().collect();
            if len > 0 && pairs.len() == len {
                let mut items = Vec::with_capacity(len);
                for i in 1..=len {
                    let item: LuaValue = t.raw_get(i).unwrap_or(LuaValue::Nil);
                    items.push(to_value(&item, depth + 1));
                }
                Value::Array(items)
            } else {
                Value::Map(
                    pairs
                        .iter()
                        .map(|(k, v)| (to_value(k, depth + 1), to_value(v, depth + 1)))
                        .collect(),
                )
            }
        }
        _ => Value::Nil, // functions, coroutines, userdata do not travel
    }
}

fn from_value(lua: &Lua, v: &Value) -> mlua::Result<LuaValue> {
    Ok(match v {
        Value::Nil => LuaValue::Nil,
        Value::Bool(b) => LuaValue::Boolean(*b),
        Value::Int(i) => LuaValue::Integer(i64::from(*i)),
        Value::Num(n) => LuaValue::Number(*n),
        Value::Str(s) => LuaValue::String(lua.create_string(s)?),
        Value::Array(items) => {
            let t = lua.create_table_with_capacity(items.len(), 0)?;
            for (i, item) in items.iter().enumerate() {
                t.raw_set(i + 1, from_value(lua, item)?)?;
            }
            LuaValue::Table(t)
        }
        Value::Map(pairs) => {
            let t = lua.create_table()?;
            for (k, v) in pairs {
                let k = from_value(lua, k)?;
                if !k.is_nil() {
                    t.raw_set(k, from_value(lua, v)?)?;
                }
            }
            LuaValue::Table(t)
        }
    })
}

fn values(args: &MultiValue) -> Vec<Value> {
    args.iter().map(|v| to_value(v, 0)).collect()
}

fn lua_args(lua: &Lua, args: &[Value]) -> mlua::Result<Vec<LuaValue>> {
    args.iter().map(|v| from_value(lua, v)).collect()
}

/// Parses a 64-bit model key: a number, "0x…" hex or plain hex text.
pub fn parse_model(v: &LuaValue) -> Option<u64> {
    match v {
        LuaValue::Integer(i) => Some(*i as u64),
        LuaValue::Number(n) if n.is_finite() && *n >= 0.0 => Some(*n as u64),
        LuaValue::String(s) => {
            let s = s.to_string_lossy();
            let h = s.trim().trim_start_matches("0x").trim_start_matches("0X");
            u64::from_str_radix(h, 16).ok()
        }
        _ => None,
    }
}

fn save_kvp(path: &Path, text: &str) {
    if let Some(dir) = path.parent() {
        let _ = fs::create_dir_all(dir);
    }
    if fs::write(path, text).is_err() {
        tracing::error!(file = %path.display(), "cannot save the KVP store (is data_dir writable?)");
    }
}

fn strip_colors(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    let mut it = s.chars().peekable();
    while let Some(c) = it.next() {
        if c == '^' && it.peek().is_some_and(|d| d.is_ascii_digit()) {
            it.next();
            continue;
        }
        out.push(c);
    }
    out
}

fn target_of(v: Option<&LuaValue>) -> mlua::Result<i64> {
    match v {
        Some(LuaValue::Integer(i)) => Ok(*i),
        Some(LuaValue::Number(n)) => Ok(*n as i64),
        Some(LuaValue::String(s)) => s
            .to_str()?
            .trim()
            .parse()
            .map_err(|_| mlua::Error::runtime("target must be a player id or -1")),
        _ => Err(mlua::Error::runtime("target must be a player id or -1")),
    }
}

fn player_id(v: &LuaValue) -> Option<u16> {
    match v {
        LuaValue::Integer(i) => u16::try_from(*i).ok(),
        LuaValue::Number(n) => u16::try_from(*n as i64).ok(),
        LuaValue::String(s) => s.to_string_lossy().trim().parse().ok(),
        _ => None,
    }
}

// ---------------------------------------------------------------- host

impl ScriptHost {
    /// Starts the resources in `dir`: those in `list` in that order, or all
    /// folders (alphabetically) if `list` is empty. A broken resource is
    /// logged and skipped.
    pub fn new(
        dir: PathBuf,
        list: &[String],
        convars: BTreeMap<String, String>,
        data_dir: PathBuf,
    ) -> ScriptHost {
        let mut host = ScriptHost {
            dir,
            data_dir,
            convars: Arc::new(convars),
            shared: Arc::new(Mutex::new(Shared::default())),
            running: vec![],
            started_at: Instant::now(),
        };
        let names: Vec<String> = if list.is_empty() {
            let mut v: Vec<String> = fs::read_dir(&host.dir)
                .map(|rd| {
                    rd.flatten()
                        .filter(|e| e.path().is_dir())
                        .map(|e| e.file_name().to_string_lossy().to_string())
                        .filter(|n| is_valid_resource_name(n))
                        .collect()
                })
                .unwrap_or_default();
            v.sort();
            v
        } else {
            list.to_vec()
        };
        if !host.dir.is_dir() {
            tracing::warn!(dir = %host.dir.display(), "resources folder not found: no resources started");
        }
        for n in names {
            if let Err(e) = host.start(&n) {
                tracing::error!(resource = %n, "could not start: {e}");
            }
        }
        host
    }

    pub fn resource_names(&self) -> Vec<String> {
        self.running.iter().map(|r| r.name.clone()).collect()
    }

    pub fn is_running(&self, name: &str) -> bool {
        self.running.iter().any(|r| r.name == name)
    }

    /// All files clients download, in resource order.
    pub fn client_files(&self) -> Vec<ClientFile> {
        self.running
            .iter()
            .flat_map(|r| r.client_files.iter().cloned())
            .collect()
    }

    pub fn set_world(&self, world: World) {
        self.shared.lock().unwrap().world = world;
    }

    pub fn take_actions(&self) -> Vec<Action> {
        std::mem::take(&mut self.shared.lock().unwrap().actions)
    }

    fn now_ms(&self) -> i64 {
        self.started_at.elapsed().as_millis() as i64
    }

    pub fn start(&mut self, name: &str) -> Result<(), String> {
        if !is_valid_resource_name(name) {
            return Err("invalid resource name".into());
        }
        if self.is_running(name) {
            return Err("already running".into());
        }
        let root = self.dir.join(name);
        if !root.is_dir() {
            return Err(format!("folder {} not found", root.display()));
        }
        let manifest = read_manifest(&root)?;
        let mut all = vec![];
        walk(&root, "", &mut all);

        // files for clients: client + shared scripts and `files`
        let mut client_paths: Vec<(String, bool)> = vec![];
        let scripts = manifest
            .shared
            .iter()
            .chain(&manifest.client)
            .map(|p| (p, true));
        for (pat, script) in scripts.chain(manifest.files.iter().map(|p| (p, false))) {
            let found = expand(&root, &all, pat);
            if found.is_empty() {
                tracing::warn!(resource = name, "no file matches '{pat}'");
            }
            for f in found {
                if !client_paths.iter().any(|(p, _)| *p == f) {
                    client_paths.push((f, script));
                }
            }
        }
        let mut client_files = vec![];
        for (p, script) in client_paths {
            if p.len() > 255 {
                return Err(format!("path too long: {p}"));
            }
            let full = root.join(&p);
            let size = fs::metadata(&full).map_err(|e| format!("{p}: {e}"))?.len();
            if size > MAX_CLIENT_FILE {
                return Err(format!("{p} is larger than {} MiB", MAX_CLIENT_FILE >> 20));
            }
            let data = fs::read(&full).map_err(|e| format!("{p}: {e}"))?;
            client_files.push(ClientFile {
                resource: name.to_string(),
                path: p,
                script,
                data: Arc::new(data),
            });
        }

        self.kvp_load(name);
        let lua = self.new_state(name, &root).map_err(|e| e.to_string())?;
        let mut server_paths = vec![];
        for pat in manifest.shared.iter().chain(&manifest.server) {
            let found = expand(&root, &all, pat);
            if found.is_empty() {
                return Err(format!("script '{pat}' not found"));
            }
            server_paths.extend(found);
        }
        for p in &server_paths {
            let src = fs::read_to_string(root.join(p)).map_err(|e| format!("{p}: {e}"))?;
            self.guard(|| lua.load(&src).set_name(format!("@{name}/{p}")).exec())
                .map_err(|e| format!("{p}: {e}"))?;
        }
        tracing::info!(
            resource = name,
            scripts = server_paths.len(),
            client_files = client_files.len(),
            "resource started"
        );
        self.running.push(Resource {
            name: name.to_string(),
            lua,
            client_files,
            fingerprint: fingerprint(&root),
        });
        self.dispatch("onResourceStart", 0, &[Value::Str(name.to_string())], false);
        Ok(())
    }

    pub fn stop(&mut self, name: &str) -> Result<(), String> {
        let Some(i) = self.running.iter().position(|r| r.name == name) else {
            return Err("not running".into());
        };
        self.dispatch("onResourceStop", 0, &[Value::Str(name.to_string())], false);
        self.running.remove(i);
        let mut sh = self.shared.lock().unwrap();
        sh.commands.retain(|_, (res, _)| res != name);
        sh.exports.retain(|(res, _), _| res != name);
        sh.kvp.remove(name);
        drop(sh);
        tracing::info!(resource = name, "resource stopped");
        Ok(())
    }

    pub fn restart(&mut self, name: &str) -> Result<(), String> {
        if self.is_running(name) {
            self.stop(name)?;
        }
        self.start(name)
    }

    /// Runs `f` with the time budget armed.
    fn guard<R>(&self, f: impl FnOnce() -> mlua::Result<R>) -> mlua::Result<R> {
        self.shared.lock().unwrap().deadline = Some(Instant::now() + CALL_BUDGET);
        let r = f();
        self.shared.lock().unwrap().deadline = None;
        r
    }

    /// Runs the handlers of `name` in every resource (for `from_net` only
    /// where the event was registered with RegisterNetEvent). Returns true if
    /// a handler called CancelEvent().
    pub fn dispatch(&mut self, name: &str, source: u16, args: &[Value], from_net: bool) -> bool {
        let mut cancelled = false;
        for r in &self.running {
            let lua = &r.lua;
            let res = self.guard(|| {
                let g = lua.globals();
                if from_net {
                    let is_net: Function = g.get("__ngm_is_net")?;
                    if !is_net.call::<bool>(name)? {
                        return Ok(false);
                    }
                }
                let f: Function = g.get("__ngm_dispatch")?;
                let mut a = vec![
                    LuaValue::String(lua.create_string(name)?),
                    LuaValue::Integer(i64::from(source)),
                ];
                a.extend(lua_args(lua, args)?);
                f.call::<bool>(MultiValue::from_iter(a))
            });
            match res {
                Ok(c) => cancelled |= c,
                Err(e) => tracing::warn!(resource = %r.name, event = name, "script error: {e}"),
            }
        }
        cancelled
    }

    /// Runs a command registered with RegisterCommand. `source` 0 = console.
    /// Returns false if no resource registered it.
    pub fn command(
        &mut self,
        name: &str,
        source: u16,
        args: &[String],
        raw: &str,
        admin: bool,
    ) -> bool {
        let owner = {
            let s = self.shared.lock().unwrap();
            s.commands.get(name).cloned()
        };
        let Some((res, restricted)) = owner else {
            return false;
        };
        if restricted && source != 0 && !admin {
            self.shared.lock().unwrap().actions.push(Action::Notice {
                target: i64::from(source),
                text: format!("/{name} is only for admins"),
            });
            return true;
        }
        let Some(r) = self.running.iter().find(|r| r.name == res) else {
            return false;
        };
        let lua = &r.lua;
        let out = self.guard(|| {
            let f: Function = lua.globals().get("__ngm_command")?;
            let t = lua.create_sequence_from(args.iter().map(String::as_str))?;
            f.call::<bool>((name, i64::from(source), t, raw))
        });
        if let Err(e) = out {
            tracing::warn!(resource = %res, command = name, "script error: {e}");
        }
        true
    }

    /// Restarts every resource whose files changed since it started (hot
    /// reload). Returns the names restarted.
    pub fn reload_changed(&mut self) -> Vec<String> {
        let changed: Vec<String> = self
            .running
            .iter()
            .filter(|r| fingerprint(&self.dir.join(&r.name)) != r.fingerprint)
            .map(|r| r.name.clone())
            .collect();
        for n in &changed {
            tracing::info!(resource = %n, "files changed: restarting");
            if let Err(e) = self.restart(n) {
                tracing::error!(resource = %n, "could not start: {e}");
            }
        }
        changed
    }

    fn kvp_path(&self, res: &str) -> PathBuf {
        self.data_dir.join("kvp").join(format!("{res}.json"))
    }

    fn kvp_load(&self, res: &str) {
        let map = fs::read_to_string(self.kvp_path(res))
            .ok()
            .and_then(|t| serde_json::from_str(&t).ok())
            .unwrap_or_default();
        self.shared.lock().unwrap().kvp.insert(res.to_string(), map);
    }

    /// Resumes due threads and timers (call every server tick).
    pub fn tick(&mut self) {
        let t = self.now_ms();
        for r in &self.running {
            let lua = &r.lua;
            let res = self.guard(|| {
                let f: Function = lua.globals().get("__ngm_tick")?;
                f.call::<()>(t)
            });
            if let Err(e) = res {
                tracing::warn!(resource = %r.name, "script error: {e}");
            }
        }
    }

    // ------------------------------------------------------------ natives

    fn new_state(&self, name: &str, root: &Path) -> mlua::Result<Lua> {
        // SAFETY: the debug library is loaded only to keep debug.traceback;
        // the rest of it is removed before any script runs.
        let lua =
            unsafe { Lua::unsafe_new_with(StdLib::ALL_SAFE | StdLib::DEBUG, LuaOptions::new()) };
        lua.set_memory_limit(MEMORY_LIMIT)?;
        let g = lua.globals();
        let dbg: Table = g.get("debug")?;
        let traceback: Function = dbg.get("traceback")?;
        let only = lua.create_table()?;
        only.set("traceback", traceback)?;
        g.set("debug", only)?;

        let shared = self.shared.clone();
        lua.set_hook(
            HookTriggers::new().every_nth_instruction(10_000),
            move |_, _| match shared.lock().unwrap().deadline {
                Some(d) if Instant::now() > d => Err(mlua::Error::runtime(format!(
                    "script ran longer than {} s and was stopped",
                    CALL_BUDGET.as_secs()
                ))),
                _ => Ok(VmState::Continue),
            },
        );

        let native = lua.create_table()?;
        let res_name = name.to_string();

        // print → server log
        {
            let res = res_name.clone();
            g.set(
                "print",
                lua.create_function(move |_, args: MultiValue| {
                    let text: Vec<String> = args
                        .iter()
                        .map(|v| match v {
                            LuaValue::String(s) => s.to_string_lossy().to_string(),
                            other => other.to_string().unwrap_or_default(),
                        })
                        .collect();
                    tracing::info!(resource = %res, "{}", strip_colors(&text.join("\t")));
                    Ok(())
                })?,
            )?;
        }

        let sh = self.shared.clone();
        native.set(
            "trigger_event",
            lua.create_function(move |lua, args: MultiValue| {
                let mut it = args.into_iter();
                let name: String = match it.next() {
                    Some(LuaValue::String(s)) => s.to_str()?.to_string(),
                    _ => {
                        return Err(mlua::Error::runtime(
                            "TriggerEvent: event name must be a string",
                        ))
                    }
                };
                let source = lua
                    .globals()
                    .get::<Option<i64>>("source")?
                    .and_then(|s| u16::try_from(s).ok())
                    .unwrap_or(0);
                let rest: MultiValue = it.collect();
                sh.lock().unwrap().actions.push(Action::LocalEvent {
                    name,
                    source,
                    args: values(&rest),
                });
                Ok(())
            })?,
        )?;

        let sh = self.shared.clone();
        native.set(
            "client_event",
            lua.create_function(move |_, args: MultiValue| {
                let v: Vec<LuaValue> = args.into_iter().collect();
                let name = match v.first() {
                    Some(LuaValue::String(s)) => s.to_str()?.to_string(),
                    _ => {
                        return Err(mlua::Error::runtime(
                            "TriggerClientEvent: event name must be a string",
                        ))
                    }
                };
                if name.len() > 255 {
                    return Err(mlua::Error::runtime(
                        "TriggerClientEvent: event name too long",
                    ));
                }
                let target = target_of(v.get(1))?;
                let rest: MultiValue = v.into_iter().skip(2).collect();
                let args = values(&rest);
                if ngm_protocol::value::encode_args(&args).is_err() {
                    return Err(mlua::Error::runtime(
                        "TriggerClientEvent: arguments too large (at most 900 bytes)",
                    ));
                }
                sh.lock()
                    .unwrap()
                    .actions
                    .push(Action::ClientEvent { target, name, args });
                Ok(())
            })?,
        )?;

        let sh = self.shared.clone();
        let res = res_name.clone();
        native.set(
            "register_command",
            lua.create_function(move |_, (cmd, restricted): (String, bool)| {
                let mut s = sh.lock().unwrap();
                if let Some((owner, _)) = s.commands.get(&cmd) {
                    if *owner != res {
                        tracing::warn!(resource = %res, "command /{cmd} of {owner} is replaced");
                    }
                }
                s.commands.insert(cmd, (res.clone(), restricted));
                Ok(())
            })?,
        )?;
        g.set("__ngm", native.clone())?;

        // ---- players
        let sh = self.shared.clone();
        g.set(
            "GetPlayers",
            lua.create_function(move |lua, ()| {
                let ids: Vec<i64> = sh
                    .lock()
                    .unwrap()
                    .world
                    .players
                    .keys()
                    .map(|&i| i64::from(i))
                    .collect();
                lua.create_sequence_from(ids)
            })?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "GetNumPlayerIndices",
            lua.create_function(move |_, ()| Ok(sh.lock().unwrap().world.players.len() as i64))?,
        )?;
        let with_player = |lua: &Lua,
                           shared: Arc<Mutex<Shared>>,
                           name: &str,
                           f: fn(&Lua, &PlayerView) -> mlua::Result<LuaValue>|
         -> mlua::Result<()> {
            lua.globals().set(
                name,
                lua.create_function(move |lua, id: LuaValue| {
                    let s = shared.lock().unwrap();
                    match player_id(&id).and_then(|i| s.world.players.get(&i)) {
                        Some(p) => f(lua, p),
                        None => Ok(LuaValue::Nil),
                    }
                })?,
            )
        };
        with_player(&lua, self.shared.clone(), "DoesPlayerExist", |_, _| {
            Ok(LuaValue::Boolean(true))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerName", |lua, p| {
            Ok(LuaValue::String(lua.create_string(&p.name)?))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerPlatform", |lua, p| {
            Ok(LuaValue::String(lua.create_string(&p.platform)?))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerEndpoint", |lua, p| {
            Ok(LuaValue::String(lua.create_string(&p.ip)?))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerCoords", |lua, p| {
            let Some(s) = p.state else {
                return Ok(LuaValue::Nil);
            };
            let t = lua.create_table()?;
            t.set("x", s.pos[0])?;
            t.set("y", s.pos[1])?;
            t.set("z", s.pos[2])?;
            Ok(LuaValue::Table(t))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerHeading", |_, p| {
            Ok(p.state
                .map_or(LuaValue::Nil, |s| LuaValue::Number(f64::from(s.heading))))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerSpeed", |_, p| {
            Ok(p.state.map_or(LuaValue::Nil, |s| {
                LuaValue::Number(f64::from(
                    (s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]).sqrt(),
                ))
            }))
        })?;
        with_player(
            &lua,
            self.shared.clone(),
            "GetPlayerVehicle",
            |lua, p| match p.state {
                Some(s) if s.flags & ngm_protocol::FLAG_IN_VEHICLE != 0 && s.vehicle_model != 0 => {
                    Ok(LuaValue::String(
                        lua.create_string(format!("0x{:016X}", s.vehicle_model))?,
                    ))
                }
                _ => Ok(LuaValue::Nil),
            },
        )?;
        // Protocol 5 sync: what a client knows of its player (unknown = nil).
        with_player(&lua, self.shared.clone(), "GetPlayerHealth", |_, p| {
            Ok(p.state.map_or(LuaValue::Nil, |s| pct(s.health)))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerArmour", |_, p| {
            Ok(p.state.map_or(LuaValue::Nil, |s| pct(s.armour)))
        })?;
        with_player(&lua, self.shared.clone(), "GetPlayerWeapon", |lua, p| {
            Ok(match p.state {
                Some(s) if s.weapon != 0 => {
                    LuaValue::String(lua.create_string(format!("0x{:08X}", s.weapon))?)
                }
                _ => LuaValue::Nil,
            })
        })?;
        for (native, flag) in [
            ("IsPlayerJumping", ngm_protocol::FLAG_JUMPING),
            ("IsPlayerAiming", ngm_protocol::FLAG_AIMING),
            ("IsPlayerShooting", ngm_protocol::FLAG_SHOOTING),
            ("IsPlayerCrouching", ngm_protocol::FLAG_CROUCHING),
            ("IsPlayerReloading", ngm_protocol::FLAG_RELOADING),
            ("IsPlayerDead", ngm_protocol::FLAG_DEAD),
            ("IsPlayerInVehicle", ngm_protocol::FLAG_IN_VEHICLE),
        ] {
            let sh = self.shared.clone();
            g.set(
                native,
                lua.create_function(move |_, id: LuaValue| {
                    let s = sh.lock().unwrap();
                    let st = player_id(&id)
                        .and_then(|i| s.world.players.get(&i))
                        .and_then(|p| p.state);
                    Ok(st.is_some_and(|s| {
                        s.flags & flag != 0 || (flag == ngm_protocol::FLAG_DEAD && s.health == 0)
                    }))
                })?,
            )?;
        }
        with_player(
            &lua,
            self.shared.clone(),
            "GetPlayerVehicleState",
            |lua, p| {
                let Some(s) = p
                    .state
                    .filter(|s| s.flags & ngm_protocol::FLAG_IN_VEHICLE != 0)
                else {
                    return Ok(LuaValue::Nil);
                };
                let t = lua.create_table()?;
                if s.vehicle_model != 0 {
                    t.set("model", format!("0x{:016X}", s.vehicle_model))?;
                }
                t.set("owner", s.vehicle_owner)?;
                t.set("seat", s.seat)?;
                for (key, bit) in [
                    ("engineOn", ngm_protocol::VEH_ENGINE_ON),
                    ("lights", ngm_protocol::VEH_LIGHTS),
                    ("highBeam", ngm_protocol::VEH_HIGH_BEAM),
                    ("siren", ngm_protocol::VEH_SIREN),
                    ("horn", ngm_protocol::VEH_HORN),
                    ("doorOpen", ngm_protocol::VEH_DOOR_OPEN),
                    ("destroyed", ngm_protocol::VEH_DESTROYED),
                ] {
                    t.set(key, s.vehicle_flags & bit != 0)?;
                }
                t.set("bodyHealth", pct(s.vehicle_body))?;
                t.set("engineHealth", pct(s.vehicle_engine))?;
                Ok(LuaValue::Table(t))
            },
        )?;
        with_player(&lua, self.shared.clone(), "GetPlayerModel", |lua, p| {
            Ok(if p.model == 0 {
                LuaValue::Nil
            } else {
                LuaValue::String(lua.create_string(format!("0x{:016X}", p.model))?)
            })
        })?;

        let sh = self.shared.clone();
        g.set(
            "DropPlayer",
            lua.create_function(move |_, (id, reason): (LuaValue, Option<String>)| {
                let id = player_id(&id)
                    .ok_or_else(|| mlua::Error::runtime("DropPlayer: invalid player id"))?;
                sh.lock().unwrap().actions.push(Action::Drop {
                    player: id,
                    reason: reason.unwrap_or_else(|| "Removed by the server".into()),
                });
                Ok(())
            })?,
        )?;
        with_player(&lua, self.shared.clone(), "GetPlayerAccountId", |_, p| {
            Ok(if p.account_id == 0 {
                LuaValue::Nil
            } else {
                LuaValue::Integer(i64::from(p.account_id))
            })
        })?;
        with_player(&lua, self.shared.clone(), "IsPlayerAdmin", |_, p| {
            Ok(LuaValue::Boolean(p.admin))
        })?;
        with_player(
            &lua,
            self.shared.clone(),
            "GetPlayerIdentifiers",
            |lua, p| {
                Ok(LuaValue::Table(lua.create_sequence_from(
                    p.identifiers.iter().map(String::as_str),
                )?))
            },
        )?;
        let sh = self.shared.clone();
        g.set(
            "BanPlayer",
            lua.create_function(
                move |_, (id, dur, reason): (LuaValue, LuaValue, Option<String>)| {
                    let id = player_id(&id)
                        .ok_or_else(|| mlua::Error::runtime("BanPlayer: invalid player id"))?;
                    let seconds = match &dur {
                        LuaValue::Nil => 0,
                        LuaValue::Integer(m) if *m >= 0 => (*m as u64) * 60,
                        LuaValue::Number(m) if *m >= 0.0 => (*m * 60.0) as u64,
                        LuaValue::String(s) => crate::admin::parse_duration(&s.to_string_lossy())
                            .ok_or_else(|| {
                            mlua::Error::runtime(
                                "BanPlayer: duration like \"30m\", \"2h\", \"7d\" or \"perm\"",
                            )
                        })?,
                        _ => {
                            return Err(mlua::Error::runtime(
                                "BanPlayer: duration in minutes or like \"7d\"",
                            ))
                        }
                    };
                    sh.lock().unwrap().actions.push(Action::Ban {
                        player: id,
                        seconds,
                        reason: reason.unwrap_or_else(|| "Banned by the server".into()),
                    });
                    Ok(())
                },
            )?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "ExecuteCommand",
            lua.create_function(move |_, line: String| {
                let line = line.trim().trim_start_matches('/').to_string();
                if !line.is_empty() {
                    sh.lock().unwrap().actions.push(Action::Command { line });
                }
                Ok(())
            })?,
        )?;

        // ---- exports between resources
        let sh = self.shared.clone();
        let res = res_name.clone();
        native.set(
            "export_register",
            lua.create_function(move |lua, (name, f): (String, Function)| {
                let key = lua.create_registry_value(f)?;
                sh.lock()
                    .unwrap()
                    .exports
                    .insert((res.clone(), name), (lua.clone(), Arc::new(key)));
                Ok(())
            })?,
        )?;
        let sh = self.shared.clone();
        native.set(
            "export_call",
            lua.create_function(move |lua, args: MultiValue| {
                let mut it = args.into_iter();
                let (Some(LuaValue::String(res)), Some(LuaValue::String(name))) =
                    (it.next(), it.next())
                else {
                    return Err(mlua::Error::runtime(
                        "exports: use exports.resource:name(...)",
                    ));
                };
                let (res, name) = (res.to_str()?.to_string(), name.to_str()?.to_string());
                let target = sh
                    .lock()
                    .unwrap()
                    .exports
                    .get(&(res.clone(), name.clone()))
                    .cloned();
                let Some((target, key)) = target else {
                    return Err(mlua::Error::runtime(format!(
                        "no export '{name}' in resource '{res}' (not started?)"
                    )));
                };
                // values travel between the two Lua states as plain data
                let rest: MultiValue = it.collect();
                let args = values(&rest);
                let f: Function = target.registry_value(&key)?;
                let out: MultiValue = f.call(MultiValue::from_iter(lua_args(&target, &args)?))?;
                let back = values(&out);
                Ok(MultiValue::from_iter(lua_args(lua, &back)?))
            })?,
        )?;

        // ---- key/value store of the resource (data_dir/kvp/<resource>.json)
        let kvp_path = self.kvp_path(name);
        for (fname, kind) in [
            ("SetResourceKvp", 0u8),
            ("SetResourceKvpInt", 1),
            ("SetResourceKvpFloat", 2),
        ] {
            let shared = self.shared.clone();
            let res = res_name.clone();
            let path = kvp_path.clone();
            g.set(
                fname,
                lua.create_function(move |_, (key, v): (String, LuaValue)| {
                    let jv = match (kind, &v) {
                        (0, LuaValue::String(s)) => {
                            serde_json::Value::String(s.to_str()?.to_string())
                        }
                        (1, LuaValue::Integer(i)) => serde_json::Value::from(*i),
                        (1, LuaValue::Number(n)) => serde_json::Value::from(*n as i64),
                        (2, LuaValue::Integer(i)) => serde_json::Value::from(*i as f64),
                        (2, LuaValue::Number(n)) => serde_json::Value::from(*n),
                        _ => return Err(mlua::Error::runtime("SetResourceKvp: wrong value type")),
                    };
                    if key.is_empty() || key.len() > 255 {
                        return Err(mlua::Error::runtime(
                            "SetResourceKvp: key must be 1–255 bytes",
                        ));
                    }
                    let mut s = shared.lock().unwrap();
                    let map = s.kvp.entry(res.clone()).or_default();
                    map.insert(key, jv);
                    let text = serde_json::to_string_pretty(map).unwrap_or_default();
                    drop(s);
                    save_kvp(&path, &text);
                    Ok(())
                })?,
            )?;
        }
        for (fname, kind) in [
            ("GetResourceKvpString", 0u8),
            ("GetResourceKvpInt", 1),
            ("GetResourceKvpFloat", 2),
        ] {
            let shared = self.shared.clone();
            let res = res_name.clone();
            g.set(
                fname,
                lua.create_function(move |lua, key: String| {
                    let v = shared
                        .lock()
                        .unwrap()
                        .kvp
                        .get(&res)
                        .and_then(|m| m.get(&key))
                        .cloned();
                    Ok(match (kind, v) {
                        (0, Some(serde_json::Value::String(t))) => {
                            LuaValue::String(lua.create_string(t)?)
                        }
                        (1, Some(serde_json::Value::Number(n))) => {
                            LuaValue::Integer(n.as_i64().unwrap_or(0))
                        }
                        (1, _) => LuaValue::Integer(0),
                        (2, Some(serde_json::Value::Number(n))) => {
                            LuaValue::Number(n.as_f64().unwrap_or(0.0))
                        }
                        (2, _) => LuaValue::Number(0.0),
                        _ => LuaValue::Nil,
                    })
                })?,
            )?;
        }
        {
            let shared = self.shared.clone();
            let res = res_name.clone();
            let path = kvp_path.clone();
            g.set(
                "DeleteResourceKvp",
                lua.create_function(move |_, key: String| {
                    let mut s = shared.lock().unwrap();
                    let text = s.kvp.get_mut(&res).and_then(|map| {
                        map.remove(&key)
                            .map(|_| serde_json::to_string_pretty(map).unwrap_or_default())
                    });
                    drop(s);
                    if let Some(text) = text {
                        save_kvp(&path, &text);
                    }
                    Ok(())
                })?,
            )?;
        }

        let sh = self.shared.clone();
        g.set(
            "SetPlayerModel",
            lua.create_function(move |_, (id, model): (LuaValue, LuaValue)| {
                let id = player_id(&id)
                    .ok_or_else(|| mlua::Error::runtime("SetPlayerModel: invalid player id"))?;
                let model = if model.is_nil() {
                    0
                } else {
                    parse_model(&model).ok_or_else(|| {
                        mlua::Error::runtime(
                            "SetPlayerModel: model must be a hex key like \"0xFBF1DAE41545B75D\"",
                        )
                    })?
                };
                sh.lock()
                    .unwrap()
                    .actions
                    .push(Action::SetModel { player: id, model });
                Ok(())
            })?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "SendNotice",
            lua.create_function(move |_, (target, text): (LuaValue, String)| {
                let target = target_of(Some(&target))?;
                sh.lock().unwrap().actions.push(Action::Notice {
                    target,
                    text: ngm_protocol::truncate_utf8(&text, 255).to_string(),
                });
                Ok(())
            })?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "SendChatMessage",
            lua.create_function(
                move |_, (target, author, text): (LuaValue, String, String)| {
                    let target = target_of(Some(&target))?;
                    sh.lock().unwrap().actions.push(Action::Chat {
                        target,
                        author: ngm_protocol::truncate_utf8(&author, 32).to_string(),
                        text: ngm_protocol::truncate_utf8(&text, 255).to_string(),
                    });
                    Ok(())
                },
            )?,
        )?;
        // built-in client events (handled by every client, see docs/SCRIPTING.md)
        let sh = self.shared.clone();
        g.set(
            "TeleportPlayer",
            lua.create_function(
                move |_, (id, x, y, z, h): (LuaValue, f64, f64, f64, Option<f64>)| {
                    let target = target_of(Some(&id))?;
                    let mut args = vec![Value::Num(x), Value::Num(y), Value::Num(z)];
                    if let Some(h) = h {
                        args.push(Value::Num(h));
                    }
                    sh.lock().unwrap().actions.push(Action::ClientEvent {
                        target,
                        name: "ngm:teleport".into(),
                        args,
                    });
                    Ok(())
                },
            )?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "SpawnVehicle",
            lua.create_function(move |_, (id, model): (LuaValue, LuaValue)| {
                let target = target_of(Some(&id))?;
                let model = parse_model(&model)
                    .ok_or_else(|| mlua::Error::runtime("SpawnVehicle: model must be a hex key"))?;
                sh.lock().unwrap().actions.push(Action::ClientEvent {
                    target,
                    name: "ngm:spawnVehicle".into(),
                    args: vec![Value::Str(format!("{model:016X}"))],
                });
                Ok(())
            })?,
        )?;

        // ---- server
        let sh = self.shared.clone();
        g.set(
            "GetServerName",
            lua.create_function(move |_, ()| Ok(sh.lock().unwrap().world.server_name.clone()))?,
        )?;
        let sh = self.shared.clone();
        g.set(
            "GetMaxPlayers",
            lua.create_function(move |_, ()| Ok(i64::from(sh.lock().unwrap().world.max_players)))?,
        )?;
        {
            let res = res_name.clone();
            g.set(
                "GetCurrentResourceName",
                lua.create_function(move |_, ()| Ok(res.clone()))?,
            )?;
        }
        let cv = self.convars.clone();
        g.set(
            "GetConvar",
            lua.create_function(move |_, (k, d): (String, Option<String>)| {
                Ok(cv.get(&k).cloned().unwrap_or_else(|| d.unwrap_or_default()))
            })?,
        )?;
        let cv = self.convars.clone();
        g.set(
            "GetConvarInt",
            lua.create_function(move |_, (k, d): (String, Option<i64>)| {
                Ok(cv
                    .get(&k)
                    .and_then(|v| v.trim().parse().ok())
                    .unwrap_or(d.unwrap_or(0)))
            })?,
        )?;

        // ---- files of resources (data, saves)
        let dir = self.dir.clone();
        g.set(
            "LoadResourceFile",
            lua.create_function(move |lua, (res, file): (String, String)| {
                let Some(rel) = safe_relative(&file).filter(|_| is_valid_resource_name(&res))
                else {
                    return Ok(LuaValue::Nil);
                };
                match fs::read(dir.join(&res).join(rel)) {
                    Ok(b) => Ok(LuaValue::String(lua.create_string(b)?)),
                    Err(_) => Ok(LuaValue::Nil),
                }
            })?,
        )?;
        let dir = self.dir.clone();
        g.set(
            "SaveResourceFile",
            lua.create_function(
                move |_, (res, file, data): (String, String, mlua::String)| {
                    let Some(rel) = safe_relative(&file).filter(|_| is_valid_resource_name(&res))
                    else {
                        return Ok(false);
                    };
                    let path = dir.join(&res).join(rel);
                    if let Some(parent) = path.parent() {
                        let _ = fs::create_dir_all(parent);
                    }
                    Ok(fs::write(path, data.as_bytes()).is_ok())
                },
            )?,
        )?;

        // ---- json
        let json = lua.create_table()?;
        json.set(
            "encode",
            lua.create_function(|lua, v: LuaValue| {
                let j: serde_json::Value = lua.from_value(v)?;
                serde_json::to_string(&j).map_err(mlua::Error::external)
            })?,
        )?;
        json.set(
            "decode",
            lua.create_function(|lua, s: String| {
                match serde_json::from_str::<serde_json::Value>(&s) {
                    Ok(j) => lua.to_value(&j),
                    Err(_) => Ok(LuaValue::Nil),
                }
            })?,
        )?;
        g.set("json", json)?;

        lua.load(PRELUDE).set_name("=prelude").exec()?;
        let _ = root;
        Ok(lua)
    }
}

#[cfg(test)]
mod tests;

/// A 0..=100 value for scripts; unknown is nil.
fn pct(v: u8) -> LuaValue {
    if v == ngm_protocol::UNKNOWN_U8 {
        LuaValue::Nil
    } else {
        LuaValue::Integer(i64::from(v))
    }
}
