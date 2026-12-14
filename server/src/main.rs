use ngm_server::config::Config;
use std::io::BufRead;
use std::path::PathBuf;
use std::process::ExitCode;

const USAGE: &str = "NextGenM Server

Usage:
  ngm-server [--config <file.toml>]
  ngm-server --print-config          example config of a standard server
  ngm-server --print-config-modded   example config of a modded server
  ngm-server --version

Without --config ./server.toml is used if it exists, else the defaults.
Log level via RUST_LOG, e.g. RUST_LOG=debug.

Server console (when started in a terminal): type help.";

fn main() -> ExitCode {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env().unwrap_or_else(|_| "info".into()),
        )
        // No color codes when running under systemd/journald or redirected.
        .with_ansi(std::io::IsTerminal::is_terminal(&std::io::stdout()))
        .init();

    let mut args = std::env::args().skip(1);
    let mut config_path: Option<PathBuf> = None;
    while let Some(arg) = args.next() {
        match arg.as_str() {
            "--config" | "-c" => match args.next() {
                Some(p) => config_path = Some(p.into()),
                None => return fail("--config needs a path"),
            },
            "--print-config" => {
                print!("{}", include_str!("../../deploy/server.toml"));
                return ExitCode::SUCCESS;
            }
            "--print-config-modded" => {
                print!("{}", include_str!("../../deploy/server-modded.toml"));
                return ExitCode::SUCCESS;
            }
            "--version" | "-V" => {
                println!(
                    "ngm-server {} (protocol {})",
                    env!("CARGO_PKG_VERSION"),
                    ngm_protocol::PROTOCOL_VERSION
                );
                return ExitCode::SUCCESS;
            }
            "--help" | "-h" => {
                println!("{USAGE}");
                return ExitCode::SUCCESS;
            }
            other => return fail(&format!("unknown argument '{other}'\n\n{USAGE}")),
        }
    }

    let cfg = match config_path {
        Some(p) => Config::load(&p),
        None if std::path::Path::new("server.toml").exists() => {
            Config::load("server.toml".as_ref())
        }
        None => Ok(Config::default()),
    };
    let cfg = match cfg {
        Ok(c) => c,
        Err(e) => return fail(&format!("config error: {e}")),
    };

    let rt = match tokio::runtime::Builder::new_current_thread()
        .enable_all()
        .build()
    {
        Ok(rt) => rt,
        Err(e) => return fail(&format!("Runtime: {e}")),
    };
    rt.block_on(async move {
        let addr = match resolve_bind(&cfg.bind, cfg.port) {
            Ok(a) => a,
            Err(e) => return fail(&e),
        };
        let socket = match ngm_server::bind_udp(addr) {
            Ok(s) => s,
            Err(e) => return fail(&format!("cannot open {addr}: {e}")),
        };
        tracing::info!(
            %addr,
            name = %cfg.name,
            mode = %cfg.mode,
            max_players = cfg.max_players,
            tick_rate = cfg.tick_rate,
            "NextGenM server running (UDP)"
        );
        let console = if std::io::IsTerminal::is_terminal(&std::io::stdin()) {
            let (tx, rx) = tokio::sync::mpsc::unbounded_channel();
            std::thread::spawn(move || {
                for line in std::io::stdin().lock().lines() {
                    let Ok(l) = line else { break };
                    if tx.send(l).is_err() {
                        break;
                    }
                }
            });
            Some(rx)
        } else {
            None
        };
        match ngm_server::run_with_console(cfg, socket, shutdown_signal(), console).await {
            Ok(()) => ExitCode::SUCCESS,
            Err(e) => fail(&format!("{e}")),
        }
    })
}

fn resolve_bind(bind: &str, port: u16) -> Result<std::net::SocketAddr, String> {
    use std::net::ToSocketAddrs;
    let host = bind.trim_start_matches('[').trim_end_matches(']');
    (host, port)
        .to_socket_addrs()
        .map_err(|e| format!("bind address '{bind}': {e}"))?
        .next()
        .ok_or_else(|| format!("bind address '{bind}' not found"))
}

fn fail(msg: &str) -> ExitCode {
    eprintln!("Error: {msg}");
    ExitCode::FAILURE
}

async fn shutdown_signal() {
    #[cfg(unix)]
    {
        use tokio::signal::unix::{signal, SignalKind};
        match signal(SignalKind::terminate()) {
            Ok(mut term) => {
                tokio::select! {
                    _ = tokio::signal::ctrl_c() => {}
                    _ = term.recv() => {}
                }
            }
            Err(_) => {
                let _ = tokio::signal::ctrl_c().await;
            }
        }
    }
    #[cfg(not(unix))]
    {
        let _ = tokio::signal::ctrl_c().await;
    }
}
