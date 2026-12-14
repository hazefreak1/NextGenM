use super::*;

struct Dir(PathBuf);

impl Drop for Dir {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn tmp(tag: &str) -> Dir {
    let d = std::env::temp_dir().join(format!(
        "ngm-script-{tag}-{}-{:?}",
        std::process::id(),
        std::thread::current().id()
    ));
    let _ = fs::remove_dir_all(&d);
    fs::create_dir_all(&d).unwrap();
    Dir(d)
}

fn resource(dir: &Path, name: &str, manifest: &str, files: &[(&str, &str)]) {
    let root = dir.join(name);
    fs::create_dir_all(&root).unwrap();
    fs::write(root.join("fxmanifest.lua"), manifest).unwrap();
    for (p, c) in files {
        let path = root.join(p);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, c).unwrap();
    }
}

fn world() -> World {
    let mut w = World {
        server_name: "Test".into(),
        max_players: 8,
        ..Default::default()
    };
    w.players.insert(
        3,
        PlayerView {
            admin: false,
            account_id: 12,
            identifiers: vec!["ip:10.0.0.1".into(), "name:lucia".into()],
            name: "Lucia".into(),
            platform: "ps5".into(),
            ip: "10.0.0.1".into(),
            state: Some(PlayerState {
                pos: [1.0, 2.0, 3.0],
                ..Default::default()
            }),
            model: 0,
        },
    );
    w
}

#[test]
fn glob() {
    assert!(glob_match("data/*.json", "data/a.json"));
    assert!(!glob_match("data/*.json", "data/x/a.json"));
    assert!(glob_match("data/**", "data/x/a.json"));
    assert!(glob_match("**/*.png", "img/a/b.png"));
    assert!(glob_match("**/*.png", "b.png"));
    assert!(glob_match("a?.txt", "ab.txt"));
    assert!(!glob_match("a?.txt", "a/.txt"));
    assert!(safe_relative("../x").is_none());
    assert!(safe_relative("/etc/passwd").is_none());
    assert!(safe_relative("a/./b").is_some());
}

#[test]
fn manifest_like_fivem() {
    let d = tmp("manifest");
    resource(
        &d.0,
        "cars",
        "fx_version 'cerulean'\ngame 'gta6'\nauthor 'Benni'\nlua54 'yes'\n\
         shared_script 'config.lua'\nserver_scripts { 'server.lua' }\n\
         client_script 'client.lua'\nfiles { 'data/*.json' }\ndata_file 'X' 'data/a.json'\n",
        &[],
    );
    let m = read_manifest(&d.0.join("cars")).unwrap();
    assert_eq!(m.shared, ["config.lua"]);
    assert_eq!(m.server, ["server.lua"]);
    assert_eq!(m.client, ["client.lua"]);
    assert_eq!(m.files, ["data/*.json"]);
    assert_eq!(m.meta["author"], "Benni");
    assert!(read_manifest(&d.0.join("missing")).is_err());
}

#[test]
fn events_commands_threads_and_files() {
    let d = tmp("events");
    resource(
        &d.0,
        "base",
        "fx_version 'cerulean'\nserver_script 'server.lua'\nclient_script 'client.lua'\nfiles { 'data/*.txt' }\n",
        &[
            ("client.lua", "-- client"),
            ("data/a.txt", "A"),
            ("data/b.txt", "BB"),
            ("data/skip.bin", "x"),
            (
                "server.lua",
                r#"
                AddEventHandler('playerJoining', function(name)
                    SendNotice(source, 'Hi ' .. name .. ' from ' .. GetPlayerPlatform(source))
                    local c = GetPlayerCoords(source)
                    TriggerClientEvent('base:pos', source, c.x, c.y, c.z, { a = 1 })
                end)
                AddEventHandler('chatMessage', function(author, text)
                    if text:find('bad') then CancelEvent() end
                end)
                RegisterNetEvent('base:fromClient', function(n) TriggerEvent('base:local', n * 2) end)
                AddEventHandler('base:notNet', function() SendNotice(-1, 'should not run') end)
                RegisterCommand('tp', function(src, args, raw)
                    TeleportPlayer(src, tonumber(args[1]), tonumber(args[2]), 3)
                end)
                RegisterCommand('admin', function() end, true)
                CreateThread(function()
                    Wait(0)
                    SendChatMessage(-1, 'Server', GetConvar('motd', 'none') .. GetConvarInt('n', 0))
                end)
                AddEventHandler('base:local', function(v)
                    SetPlayerModel(3, '0xFBF1DAE41545B75D')
                    print(json.encode({ v = v }))
                end)
                "#,
            ),
        ],
    );
    let mut cv = BTreeMap::new();
    cv.insert("motd".into(), "Welcome".into());
    cv.insert("n".into(), "7".into());
    let mut h = ScriptHost::new(d.0.clone(), &[], cv, d.0.join("data"));
    assert_eq!(h.resource_names(), ["base"]);
    let files: Vec<String> = h.client_files().iter().map(|f| f.path.clone()).collect();
    assert_eq!(files, ["client.lua", "data/a.txt", "data/b.txt"]);
    h.set_world(world());

    h.dispatch("playerJoining", 3, &[Value::Str("Lucia".into())], false);
    let a = h.take_actions();
    assert_eq!(
        a[0],
        Action::Notice {
            target: 3,
            text: "Hi Lucia from ps5".into()
        }
    );
    assert!(
        matches!(&a[1], Action::ClientEvent { target: 3, name, args } if name == "base:pos" && args.len() == 4)
    );

    assert!(h.dispatch(
        "chatMessage",
        3,
        &[Value::Str("L".into()), Value::Str("bad word".into())],
        false
    ));
    assert!(!h.dispatch(
        "chatMessage",
        3,
        &[Value::Str("L".into()), Value::Str("ok".into())],
        false
    ));

    // from a client: only registered net events
    h.dispatch("base:notNet", 3, &[], true);
    assert!(h.take_actions().is_empty());
    h.dispatch("base:fromClient", 3, &[Value::Int(21)], true);
    let a = h.take_actions();
    assert_eq!(
        a,
        [Action::LocalEvent {
            name: "base:local".into(),
            source: 3,
            args: vec![Value::Int(42)]
        }]
    );
    h.dispatch("base:local", 3, &[Value::Int(42)], false);
    assert_eq!(
        h.take_actions(),
        [Action::SetModel {
            player: 3,
            model: 0xFBF1_DAE4_1545_B75D
        }]
    );

    assert!(h.command("tp", 3, &["10".into(), "20".into()], "tp 10 20", false));
    assert!(
        matches!(&h.take_actions()[0], Action::ClientEvent { name, args, .. }
        if name == "ngm:teleport" && args[..2] == [Value::Num(10.0), Value::Num(20.0)])
    );
    assert!(!h.command("nope", 3, &[], "nope", false));
    assert!(h.command("admin", 3, &[], "admin", false));
    assert!(matches!(&h.take_actions()[0], Action::Notice { .. }));

    h.tick(); // the thread starts and waits one tick
    assert!(h.take_actions().is_empty());
    h.tick();
    assert_eq!(
        h.take_actions(),
        [Action::Chat {
            target: -1,
            author: "Server".into(),
            text: "Welcome7".into()
        }]
    );

    h.restart("base").unwrap();
    assert!(h.is_running("base"));
    h.stop("base").unwrap();
    assert!(!h.command("tp", 3, &[], "tp", false));
}

#[test]
fn endless_loop_is_stopped_and_broken_resources_skipped() {
    let d = tmp("loop");
    resource(
        &d.0,
        "a_loop",
        "server_script 's.lua'",
        &[(
            "s.lua",
            "AddEventHandler('x', function() while true do end end)",
        )],
    );
    resource(
        &d.0,
        "b_broken",
        "server_script 's.lua'",
        &[("s.lua", "this is not lua")],
    );
    resource(&d.0, "c_missing", "server_script 'nope.lua'", &[]);
    resource(
        &d.0,
        "d_ok",
        "server_script 's.lua'",
        &[(
            "s.lua",
            "AddEventHandler('x', function() SendNotice(-1, 'ok') end)",
        )],
    );
    let mut h = ScriptHost::new(d.0.clone(), &[], BTreeMap::new(), d.0.join("data"));
    assert_eq!(h.resource_names(), ["a_loop", "d_ok"]);
    let t = Instant::now();
    h.dispatch("x", 0, &[], false);
    assert!(t.elapsed() < CALL_BUDGET * 3);
    // the other resource still ran
    assert_eq!(h.take_actions().len(), 1);
}

#[test]
fn resource_files_stay_inside() {
    let d = tmp("files");
    resource(
        &d.0,
        "save",
        "server_script 's.lua'",
        &[(
            "s.lua",
            r#"
            ok1 = SaveResourceFile('save', 'db/players.json', json.encode({ n = 1 }))
            ok2 = SaveResourceFile('save', '../escape.txt', 'x')
            loaded = json.decode(LoadResourceFile('save', 'db/players.json')).n
            AddEventHandler('check', function()
                if ok1 and not ok2 and loaded == 1 and LoadResourceFile('save', '../../x') == nil then
                    SendNotice(-1, 'fine')
                end
            end)
            "#,
        )],
    );
    let mut h = ScriptHost::new(
        d.0.clone(),
        &["save".into()],
        BTreeMap::new(),
        d.0.join("data"),
    );
    h.dispatch("check", 0, &[], false);
    assert_eq!(h.take_actions().len(), 1);
    assert!(!d.0.join("escape.txt").exists());
}

#[test]
fn example_resources_work() {
    let dir = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../deploy/resources");
    let mut cv = BTreeMap::new();
    cv.insert("motd".into(), "Hi there".into());
    let mut h = ScriptHost::new(dir, &[], cv, std::env::temp_dir().join("ngm-example-data"));
    assert_eq!(h.resource_names(), ["assets-demo", "basic"]);
    let files: Vec<String> = h
        .client_files()
        .iter()
        .map(|f| format!("{}/{}", f.resource, f.path))
        .collect();
    assert_eq!(
        files,
        [
            "assets-demo/client.lua",
            "assets-demo/data/spawnpoints.json"
        ]
    );
    h.set_world(world());
    h.dispatch("playerJoining", 3, &[Value::Str("Lucia".into())], false);
    let a = h.take_actions();
    assert!(a
        .iter()
        .any(|a| matches!(a, Action::ClientEvent { name, args, .. }
        if name == "assets-demo:spawn" && matches!(args[0], Value::Int(1 | 2)))));
    assert!(a.contains(&Action::Notice {
        target: 3,
        text: "Hi there".into()
    }));
    assert!(h.command("players", 3, &[], "players", false));
    assert!(matches!(&h.take_actions()[0], Action::Chat { text, .. } if text.contains("#3 Lucia")));
    assert!(h.command(
        "car",
        3,
        &["0x1A57DBC37E9F7092".into()],
        "car 0x1A57DBC37E9F7092",
        false
    ));
    assert!(
        matches!(&h.take_actions()[0], Action::ClientEvent { name, args, .. }
        if name == "ngm:spawnVehicle" && args[0] == Value::Str("1A57DBC37E9F7092".into()))
    );
    assert!(h.command("car", 3, &["zz".into()], "car zz", false));
    assert!(
        matches!(&h.take_actions()[0], Action::Chat { text, .. } if text == "Invalid model key")
    );
}

#[test]
fn exports_kvp_admin_natives_and_hot_reload() {
    let d = tmp("v21");
    resource(
        &d.0,
        "bank",
        "server_script 's.lua'",
        &[(
            "s.lua",
            r#"
            exports('balance', function(id) return GetResourceKvpInt('money:' .. id), 'EUR' end)
            exports('pay', function(id, amount)
                SetResourceKvpInt('money:' .. id, GetResourceKvpInt('money:' .. id) + amount)
                return true
            end)
            "#,
        )],
    );
    resource(
        &d.0,
        "shop",
        "server_script 's.lua'",
        &[(
            "s.lua",
            r#"
            RegisterCommand('buy', function(src)
                exports.bank:pay(src, 50)
                local money, cur = exports['bank']:balance(src)
                SetResourceKvp('last', GetPlayerName(src))
                SendNotice(src, money .. ' ' .. cur .. ' ' .. tostring(IsPlayerAdmin(src)) .. ' ' .. GetPlayerIdentifiers(src)[2])
            end)
            RegisterCommand('punish', function(src, args)
                BanPlayer(tonumber(args[1]), '2h', 'griefing')
                ExecuteCommand('say done')
            end, true)
            RegisterCommand('missing', function() exports.nope:thing() end)
            "#,
        )],
    );
    let data = d.0.join("data");
    let mut h = ScriptHost::new(d.0.clone(), &[], BTreeMap::new(), data.clone());
    let mut w = world();
    w.players.get_mut(&3).unwrap().admin = true;
    h.set_world(w);
    assert!(h.command("buy", 3, &[], "buy", false));
    assert_eq!(
        h.take_actions(),
        [Action::Notice {
            target: 3,
            text: "50 EUR true name:lucia".into()
        }]
    );
    assert!(h.command("buy", 3, &[], "buy", false));
    assert!(
        matches!(&h.take_actions()[0], Action::Notice { text, .. } if text.starts_with("100 EUR"))
    );
    // a calling error does not break the host
    assert!(h.command("missing", 3, &[], "missing", false));
    assert!(h.take_actions().is_empty());

    // restricted: only admins (or the console)
    assert!(h.command("punish", 3, &["4".into()], "punish 4", false));
    assert!(
        matches!(&h.take_actions()[0], Action::Notice { text, .. } if text.contains("only for admins"))
    );
    assert!(h.command("punish", 3, &["4".into()], "punish 4", true));
    assert_eq!(
        h.take_actions(),
        [
            Action::Ban {
                player: 4,
                seconds: 7200,
                reason: "griefing".into()
            },
            Action::Command {
                line: "say done".into()
            }
        ]
    );

    // the KVP store survives a restart of the server
    drop(h);
    let mut h = ScriptHost::new(d.0.clone(), &[], BTreeMap::new(), data.clone());
    h.set_world(world());
    assert!(h.command("buy", 3, &[], "buy", false));
    assert!(
        matches!(&h.take_actions()[0], Action::Notice { text, .. } if text.starts_with("150 EUR false"))
    );
    assert!(data.join("kvp").join("shop.json").exists());

    // hot reload: a changed file restarts the resource
    assert!(h.reload_changed().is_empty());
    std::thread::sleep(std::time::Duration::from_millis(20));
    fs::write(
        d.0.join("shop").join("s.lua"),
        "RegisterCommand('buy', function(src) SendNotice(src, 'new version') end)",
    )
    .unwrap();
    assert_eq!(h.reload_changed(), ["shop"]);
    assert!(h.command("buy", 3, &[], "buy", false));
    assert_eq!(
        h.take_actions(),
        [Action::Notice {
            target: 3,
            text: "new version".into()
        }]
    );
    assert!(
        !h.command("punish", 0, &[], "punish", true),
        "old commands are gone"
    );
}
