mod config;
mod hotkeys;
mod window;

use log::{error, warn, LevelFilter};
use std::path::PathBuf;
use tauri::Manager;
use tauri_plugin_log::{Target, TargetKind};

struct AppState {
    backend_port: u16,
    window_shortcuts: [bool; 2],
}

#[tauri::command]
fn get_window_shortcuts(state: tauri::State<'_, AppState>) -> [bool; 2] {
    state.window_shortcuts
}

#[tauri::command]
fn get_ws_port(state: tauri::State<'_, AppState>) -> u16 {
    state.backend_port
}

#[tauri::command]
fn get_app_version() -> &'static str {
    env!("CARGO_PKG_VERSION")
}

fn executable_dir() -> PathBuf {
    match std::env::current_exe()
        .ok()
        .and_then(|path| path.parent().map(PathBuf::from))
    {
        Some(path) => path,
        None => {
            warn!("unable to resolve executable directory; using '.'");
            PathBuf::from(".")
        }
    }
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    tauri::Builder::default()
        .plugin(tauri_plugin_global_shortcut::Builder::new().build())
        .invoke_handler(tauri::generate_handler![
            get_ws_port,
            get_app_version,
            get_window_shortcuts,
            window::set_compact,
            window::set_pinned
        ])
        .setup(|app| {
            let app_dir = executable_dir();
            let logger = tauri_plugin_log::Builder::new()
                .targets([
                    Target::new(TargetKind::Stdout),
                    Target::new(TargetKind::Folder {
                        path: app_dir.clone(),
                        file_name: Some("ra2_trainer_frontend.log".to_string()),
                    }),
                ])
                .level(LevelFilter::Info)
                .build();
            app.handle().plugin(logger)?;

            let app_config = config::load_app_config(&app_dir).unwrap_or_else(|message| {
                error!("{message}; using default client configuration");
                config::AppConfig::default()
            });
            hotkeys::register(app, &app_config.hotkeys);
            let window_shortcuts = if app_config.ra2_trainer.window_shortcuts {
                hotkeys::register_window_shortcuts(app)
            } else {
                [false; 2]
            };
            app.manage(AppState {
                backend_port: app_config.ra2_trainer.port,
                window_shortcuts,
            });

            let window_config = config::load_window_config(&app_dir).unwrap_or_else(|message| {
                error!("{message}; using default window size");
                None
            });
            window::configure(app, app_dir, window_config);
            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("error while running Mental Omega Local Assist");
}
