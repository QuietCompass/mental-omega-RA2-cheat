use crate::config::{save_window_config, WindowConfig};
use log::{error, info};
use std::path::PathBuf;
use std::sync::{Arc, Mutex};
use std::time::Duration;
use tauri::{Manager, WebviewWindow};

const SAVE_INTERVAL: Duration = Duration::from_millis(1000);

pub struct WindowMode {
    normal: WindowConfig,
    compact: bool,
    restore_maximized: bool,
}

type SharedMode = Arc<Mutex<WindowMode>>;

fn fit(size: WindowConfig, scale: f64, work: tauri::PhysicalSize<u32>) -> WindowConfig {
    let limit = |px: u32, available: u32, margin: f64| {
        let min = (300.0 * scale).round() as u32;
        let max = available.saturating_sub((margin * scale).ceil() as u32);
        px.clamp(min, max.max(min))
    };
    WindowConfig {
        width: limit(size.width, work.width, 24.0),
        height: limit(size.height, work.height, 52.0),
    }
}

fn resize(window: &WebviewWindow, size: WindowConfig) -> tauri::Result<WindowConfig> {
    let monitor = window.current_monitor()?;
    let scale = window.scale_factor()?;
    let size = monitor
        .as_ref()
        .map_or(size, |m| fit(size, scale, m.work_area().size));
    window.set_size(tauri::PhysicalSize::new(size.width, size.height))?;
    // The compact view may have been dragged into the bottom right corner.
    if let Some(monitor) = monitor {
        let area = monitor.work_area();
        let pos = window.outer_position()?;
        let outer = window.outer_size()?;
        let x = pos.x.clamp(
            area.position.x,
            area.position.x + area.size.width.saturating_sub(outer.width) as i32,
        );
        let y = pos.y.clamp(
            area.position.y,
            area.position.y + area.size.height.saturating_sub(outer.height) as i32,
        );
        if x != pos.x || y != pos.y {
            window.set_position(tauri::PhysicalPosition::new(x, y))?;
        }
    }
    Ok(size)
}

#[tauri::command]
pub fn set_pinned(window: WebviewWindow, enabled: bool) -> Result<(), String> {
    window.set_always_on_top(enabled).map_err(|e| e.to_string())
}

#[tauri::command]
pub fn set_compact(
    window: WebviewWindow,
    mode: tauri::State<'_, SharedMode>,
    enabled: bool,
) -> Result<(), String> {
    let maximized = window.is_maximized().map_err(|e| e.to_string())?;
    let scale = window.scale_factor().map_err(|e| e.to_string())?;
    let (normal, restore_maximized) = {
        let mut state = mode.lock().map_err(|e| e.to_string())?;
        if state.compact == enabled {
            return Ok(());
        }
        if enabled {
            state.restore_maximized = maximized;
            state.compact = true;
        }
        (state.normal, state.restore_maximized)
    };
    // Never hold the resize listener's mutex during native window operations.
    let change = || -> tauri::Result<()> {
        if maximized {
            window.unmaximize()?;
        }
        if enabled {
            resize(
                &window,
                WindowConfig {
                    width: (340.0 * scale).round() as u32,
                    height: (420.0 * scale).round() as u32,
                },
            )?;
        } else {
            resize(&window, normal)?;
            if restore_maximized {
                window.maximize()?;
            }
        }
        Ok(())
    };
    let result = change();
    mode.lock().map_err(|e| e.to_string())?.compact =
        if result.is_ok() { enabled } else { !enabled };
    result.map_err(|e| e.to_string())
}

pub fn configure(app: &tauri::App, executable_dir: PathBuf, saved: Option<WindowConfig>) {
    let Some(window) = app.get_webview_window("main") else {
        error!("main webview window was not created");
        return;
    };
    // Tauri creates the first window in logical pixels. Runtime TOML stores physical pixels.
    let initial = saved.unwrap_or_else(|| {
        window
            .inner_size()
            .map(|s| WindowConfig {
                width: s.width,
                height: s.height,
            })
            .unwrap_or_default()
    });
    let normal = resize(&window, initial).unwrap_or_else(|error| {
        error!("failed to apply saved window size: {error}");
        initial
    });
    let current = Arc::new(Mutex::new(WindowMode {
        normal,
        compact: false,
        restore_maximized: false,
    }));
    app.manage(Arc::clone(&current));
    let resize_state = Arc::clone(&current);
    let handle = app.handle().clone();
    window.on_window_event(move |event| {
        let tauri::WindowEvent::Resized(size) = event else {
            return;
        };
        if size.width == 0 || size.height == 0 {
            return;
        }
        let Some(window) = handle.get_webview_window("main") else {
            return;
        };
        if window.is_maximized().unwrap_or(false) || window.is_minimized().unwrap_or(false) {
            return;
        }
        let Ok(mut state) = resize_state.lock() else {
            error!("window-size state lock was poisoned");
            return;
        };
        if !state.compact {
            state.normal = WindowConfig {
                width: size.width,
                height: size.height,
            };
        }
    });

    std::thread::spawn(move || {
        let mut last_saved = saved;
        loop {
            std::thread::sleep(SAVE_INTERVAL);
            let Ok(state) = current.lock() else {
                error!("window-size state lock was poisoned");
                return;
            };
            let next = state.normal;
            drop(state);
            if Some(next) == last_saved {
                continue;
            }
            match save_window_config(&executable_dir, next) {
                Ok(()) => {
                    last_saved = Some(next);
                    info!("saved window size: {}x{}", next.width, next.height);
                }
                Err(error) => error!("{error}"),
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn size_respects_dpi_and_work_area() {
        let work = tauri::PhysicalSize::new(1920, 1040);
        assert_eq!(
            fit(
                WindowConfig {
                    width: 0,
                    height: 2300
                },
                1.5,
                work
            ),
            WindowConfig {
                width: 450,
                height: 962
            }
        );
        let standard = WindowConfig {
            width: 690,
            height: 975,
        };
        assert_eq!(
            fit(standard, 1.5, tauri::PhysicalSize::new(2560, 1400)),
            standard
        );
    }
}
