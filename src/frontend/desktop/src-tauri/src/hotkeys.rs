use global_hotkey::HotKeyState;
use log::{debug, error};
use std::collections::HashMap;
use std::str::FromStr;
use tauri::{Emitter, Manager};
use tauri_plugin_global_shortcut::{Code, GlobalShortcutExt, Modifiers, Shortcut};

pub fn register_window_shortcuts(app: &tauri::App) -> [bool; 2] {
    [Code::Space, Code::KeyU].map(|key| {
        let shortcut = Shortcut::new(Some(Modifiers::CONTROL | Modifiers::ALT), key);
        let result = app
            .global_shortcut()
            .on_shortcut(shortcut, move |app, _, event| {
                if event.state != HotKeyState::Pressed {
                    return;
                }
                let Some(window) = app.get_webview_window("main") else {
                    return;
                };
                let result = if key == Code::KeyU {
                    // Reading a selection must not take focus away from the game.
                    window.emit("capture-selection", ())
                } else if window.is_focused().unwrap_or(false) {
                    window.minimize()
                } else {
                    window
                        .unminimize()
                        .and_then(|_| window.show())
                        .and_then(|_| window.set_focus())
                };
                if let Err(error) = result {
                    error!("window shortcut {key:?} failed: {error}");
                }
            });
        if let Err(error) = result {
            error!("failed to register Ctrl+Alt+{key:?}: {error}");
            return false;
        }
        true
    })
}

pub fn register(app: &tauri::App, hotkeys: &HashMap<String, String>) {
    for (feature_label, key_name) in hotkeys {
        let Ok(key_code) = Code::from_str(key_name) else {
            error!("invalid hotkey code '{key_name}' for '{feature_label}'");
            continue;
        };
        let shortcut = Shortcut::new(Some(Modifiers::ALT), key_code);
        let emitted_label = feature_label.clone();
        if let Err(error) =
            app.global_shortcut()
                .on_shortcut(shortcut, move |app_handle, shortcut, event| {
                    if event.state != HotKeyState::Pressed {
                        return;
                    }
                    debug!("hotkey pressed for '{}': {:?}", emitted_label, shortcut.key);
                    if let Err(error) = app_handle.emit(
                        "hotkey-pressed",
                        serde_json::json!({
                            "key": format!("{}", shortcut.key),
                            "labelName": emitted_label,
                        }),
                    ) {
                        error!("failed to emit hotkey event: {error}");
                    }
                })
        {
            error!(
                "failed to register Alt+{key_name} for \
                 '{feature_label}': {error}"
            );
        }
    }
}
