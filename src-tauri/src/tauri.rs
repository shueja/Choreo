use crate::built::BuildInfo;
use crate::{api::*, logging, server_host};
use logging::now_str;
use std::fs;
use std::io::Write;
use std::path::PathBuf;
use tauri::Manager;
use tracing_appender::non_blocking::WorkerGuard;
use tracing_subscriber::{layer::SubscriberExt, util::SubscriberInitExt};

fn setup_tracing() -> Vec<WorkerGuard> {
    let file = if let Some(log_dir) = dirs::data_local_dir().map(|d| d.join("choreo/log")) {
        if let Err(e) = fs::create_dir_all(&log_dir) {
            tracing::error!("Failed to create log directory: {}", e);
        }
        let log_file_name = format!("choreo-{}.log", now_str().replace([':', '.'], "-"));
        match fs::File::create(log_dir.join(log_file_name)) {
            Ok(file) => Some(file),
            Err(e) => {
                tracing::error!("Failed to create log file: {}", e);
                None
            }
        }
    } else {
        None
    };

    let mut guards = Vec::new();

    let (std_io, guard_std_io) = tracing_appender::non_blocking(std::io::stdout());
    guards.push(guard_std_io);
    let registry = tracing_subscriber::registry().with(
        tracing_subscriber::fmt::layer()
            .with_writer(std_io)
            .event_format(logging::CompactFormatter { ansicolor: true }),
    );

    if let Some(mut log_file) = file {
        if let Err(e) = log_file.write_all(BuildInfo::from_build().to_string().as_bytes()) {
            tracing::error!("Failed to write build info to log file: {}", e);
        }

        let (file_writer, _guard_file) = tracing_appender::non_blocking(log_file);
        guards.push(_guard_file);

        registry
            .with(
                tracing_subscriber::fmt::layer()
                    .with_writer(file_writer)
                    .event_format(logging::CompactFormatter { ansicolor: false }),
            )
            .init();
    } else {
        registry.init();
    }

    guards
}

pub fn run_tauri(project: Option<PathBuf>) {
    let guards = setup_tracing();

    tracing::info!(
        "Starting Choreo {} {}",
        env!("CARGO_PKG_VERSION"),
        current_platform::CURRENT_PLATFORM
    );

    tauri::Builder::default()
        .plugin(tauri_plugin_fs::init())
        .plugin(tauri_plugin_dialog::init())
        .setup(move |app| {
            let server = app
                .path()
                .resource_dir()
                .map_err(|error| format!("Cannot locate native libraries: {error}"))
                .and_then(|path| server_host::ServerHost::start(project.as_deref(), &path));
            app.app_handle().manage(server_host::ServerState(server));
            Ok(())
        })
        .invoke_handler(tauri::generate_handler![
            server_host::server_url,
            open_in_explorer,
            relative_codegen_folder,
            open_snapshot_diagnostic_file
        ])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");

    drop(guards);
}
