use crate::config::{save_window_config, WindowConfig};
use log::{error, info};
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::Duration;
use tauri::Manager;

const SAVE_INTERVAL: Duration = Duration::from_millis(1000);

pub fn configure(app: &tauri::App, executable_dir: PathBuf, initial: WindowConfig) {
    let Some(window) = app.get_webview_window("main") else {
        error!("main webview window was not created");
        return;
    };
    if let Err(error) = window.set_size(tauri::PhysicalSize::new(initial.width, initial.height)) {
        error!("failed to apply saved window size: {error}");
    }

    let current = Arc::new(Mutex::new(initial));
    let resize_state = Arc::clone(&current);
    window.on_window_event(move |event| {
        let tauri::WindowEvent::Resized(size) = event else {
            return;
        };
        let Ok(mut state) = resize_state.lock() else {
            error!("window-size state lock was poisoned");
            return;
        };
        state.width = size.width;
        state.height = size.height;
    });

    std::thread::spawn(move || {
        let mut last_saved = initial;
        loop {
            std::thread::sleep(SAVE_INTERVAL);
            let Ok(state) = current.lock() else {
                error!("window-size state lock was poisoned");
                return;
            };
            let next = *state;
            drop(state);
            if next == last_saved {
                continue;
            }
            match save_window_config(&executable_dir, next) {
                Ok(()) => {
                    last_saved = next;
                    info!("saved window size: {}x{}", next.width, next.height);
                }
                Err(error) => error!("{error}"),
            }
        }
    });
}
