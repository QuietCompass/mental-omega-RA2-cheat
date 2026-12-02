use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::Path;

const APP_CONFIG_FILENAME: &str = "ra2_trainer.toml";
const WINDOW_CONFIG_FILENAME: &str = "ra2_trainer_runtime.toml";

#[derive(Debug, Deserialize)]
pub struct AppConfig {
    pub ra2_trainer: BackendConfig,
    #[serde(default)]
    pub hotkeys: HashMap<String, String>,
}

impl Default for AppConfig {
    fn default() -> Self {
        Self {
            ra2_trainer: BackendConfig { port: 35271 },
            hotkeys: HashMap::new(),
        }
    }
}

#[derive(Debug, Deserialize)]
pub struct BackendConfig {
    pub port: u16,
}

#[derive(Debug, Deserialize, Serialize, Clone, Copy, PartialEq, Eq)]
pub struct WindowConfig {
    pub width: u32,
    pub height: u32,
}

impl Default for WindowConfig {
    fn default() -> Self {
        Self {
            width: 460,
            height: 650,
        }
    }
}

#[derive(Debug, Deserialize, Serialize)]
struct RuntimeConfig {
    window: WindowConfig,
}

pub fn load_app_config(executable_dir: &Path) -> Result<AppConfig, String> {
    let path = executable_dir.join(APP_CONFIG_FILENAME);
    if !path.exists() {
        return Ok(AppConfig::default());
    }
    let content =
        fs::read_to_string(&path).map_err(|error| format!("failed to read {path:?}: {error}"))?;
    toml::from_str(&content).map_err(|error| format!("failed to parse {path:?}: {error}"))
}

pub fn load_window_config(executable_dir: &Path) -> Result<WindowConfig, String> {
    let path = executable_dir.join(WINDOW_CONFIG_FILENAME);
    if !path.exists() {
        let config = WindowConfig::default();
        save_window_config(executable_dir, config)?;
        return Ok(config);
    }
    let content =
        fs::read_to_string(&path).map_err(|error| format!("failed to read {path:?}: {error}"))?;
    let runtime: RuntimeConfig =
        toml::from_str(&content).map_err(|error| format!("failed to parse {path:?}: {error}"))?;
    Ok(runtime.window)
}

pub fn save_window_config(executable_dir: &Path, window: WindowConfig) -> Result<(), String> {
    let path = executable_dir.join(WINDOW_CONFIG_FILENAME);
    let content = toml::to_string(&RuntimeConfig { window })
        .map_err(|error| format!("failed to serialize window state: {error}"))?;
    fs::write(&path, content).map_err(|error| format!("failed to write {path:?}: {error}"))
}
