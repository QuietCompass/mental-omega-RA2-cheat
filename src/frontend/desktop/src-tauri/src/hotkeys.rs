use global_hotkey::HotKeyState;
use log::{debug, error};
use std::collections::HashMap;
use std::str::FromStr;
use tauri::Emitter;
use tauri_plugin_global_shortcut::{Code, GlobalShortcutExt, Modifiers, Shortcut};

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
