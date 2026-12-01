use std::io::{BufRead, BufReader};
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::{Mutex, mpsc};
use std::time::Duration;

use serde::Deserialize;
use tauri::State;

const STARTUP_TIMEOUT: Duration = Duration::from_secs(30);

#[derive(Deserialize)]
struct ReadyMessage {
    #[serde(rename = "type")]
    kind: String,
    url: String,
}

pub struct ServerHost {
    child: Mutex<Child>,
    url: String,
}

pub struct ServerState(pub Result<ServerHost, String>);

fn executable(name: &str, variable: &str) -> Result<PathBuf, String> {
    if let Some(path) = std::env::var_os(variable) {
        return Ok(PathBuf::from(path));
    }
    let executable = std::env::current_exe().map_err(|error| error.to_string())?;
    let parent = executable
        .parent()
        .ok_or("Cannot find the desktop executable directory")?;
    Ok(parent.join(format!("{name}{}", std::env::consts::EXE_SUFFIX)))
}

impl ServerHost {
    pub fn start(project: Option<&Path>, runtime_dir: &Path) -> Result<Self, String> {
        let server = executable("choreo_server", "CHOREO_SERVER_BIN")?;
        let generator = executable("generator", "CHOREO_GENERATOR_BIN")?;
        if !generator.is_file() {
            return Err(format!(
                "Generator executable not found: {}",
                generator.display()
            ));
        }
        let mut command = Command::new(&server);
        command
            .arg("--no-browser")
            .arg("--generator")
            .arg(generator)
            .args([
                "--allowed-origin",
                "tauri://localhost",
                "--allowed-origin",
                "http://tauri.localhost",
                "--allowed-origin",
                "https://tauri.localhost",
                "--allowed-origin",
                "http://localhost:1420",
            ])
            .stdin(Stdio::null())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped());
        if let Some(path) = project {
            command.arg("--project").arg(path);
        }
        #[cfg(windows)]
        let library_path_variable = "PATH";
        #[cfg(target_os = "macos")]
        let library_path_variable = "DYLD_LIBRARY_PATH";
        #[cfg(all(unix, not(target_os = "macos")))]
        let library_path_variable = "LD_LIBRARY_PATH";
        let paths = std::iter::once(runtime_dir.to_path_buf())
            .chain(server.parent().map(Path::to_path_buf))
            .chain(
                std::env::var_os(library_path_variable)
                    .into_iter()
                    .flat_map(|paths| std::env::split_paths(&paths).collect::<Vec<_>>()),
            );
        let library_path = std::env::join_paths(paths)
            .map_err(|error| format!("Invalid native library search path: {error}"))?;
        command.env(library_path_variable, library_path);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            command.creation_flags(0x08000000);
        }
        let mut child = command
            .spawn()
            .map_err(|error| format!("Cannot start {}: {error}", server.display()))?;
        let Some(stdout) = child.stdout.take() else {
            let _ = child.kill();
            let _ = child.wait();
            return Err("Cannot read server startup".into());
        };
        let Some(stderr) = child.stderr.take() else {
            let _ = child.kill();
            let _ = child.wait();
            return Err("Cannot read server diagnostics".into());
        };
        std::thread::spawn(move || {
            for line in BufReader::new(stderr).lines() {
                match line {
                    Ok(line) => tracing::warn!(target: "choreo_server", "{line}"),
                    Err(error) => {
                        tracing::error!("Cannot read server diagnostics: {error}");
                        break;
                    }
                }
            }
        });
        let (sender, receiver) = mpsc::sync_channel(1);
        std::thread::spawn(move || {
            let mut reader = BufReader::new(stdout);
            let mut first = String::new();
            let result = reader.read_line(&mut first).map(|_| first);
            let _ = sender.send(result);
            for line in reader.lines() {
                match line {
                    Ok(line) => tracing::info!(target: "choreo_server", "{line}"),
                    Err(error) => {
                        tracing::error!("Cannot read server output: {error}");
                        break;
                    }
                }
            }
        });
        let ready = receiver
            .recv_timeout(STARTUP_TIMEOUT)
            .map_err(|error| format!("Server did not become ready: {error}"))
            .and_then(|line| line.map_err(|error| format!("Cannot read server startup: {error}")))
            .and_then(|line| {
                serde_json::from_str::<ReadyMessage>(&line)
                    .map_err(|error| format!("Invalid server startup message: {error}"))
            })
            .and_then(|ready| {
                let port = ready
                    .url
                    .strip_prefix("http://127.0.0.1:")
                    .and_then(|port| port.parse::<u16>().ok());
                if ready.kind != "ready" || !port.is_some_and(|port| port != 0) {
                    return Err("Server returned an unexpected startup URL".into());
                }
                Ok(ready.url)
            });
        match ready {
            Ok(url) => Ok(Self {
                child: Mutex::new(child),
                url,
            }),
            Err(error) => {
                let _ = child.kill();
                let _ = child.wait();
                Err(error)
            }
        }
    }
}

impl Drop for ServerHost {
    fn drop(&mut self) {
        if let Ok(child) = self.child.get_mut() {
            if let Err(error) = child.kill() {
                tracing::warn!("Could not stop the Choreo server: {error}");
            }
            if let Err(error) = child.wait() {
                tracing::warn!("Could not wait for the Choreo server: {error}");
            }
        }
    }
}

#[tauri::command]
pub fn server_url(server: State<'_, ServerState>) -> Result<String, String> {
    server
        .0
        .as_ref()
        .map(|host| host.url.clone())
        .map_err(Clone::clone)
}

#[cfg(test)]
mod tests {
    use std::io::{Read, Write};
    use std::net::TcpStream;
    use std::time::Duration;

    use super::{ServerHost, executable};

    fn suppress_crash_dialogs() {
        #[cfg(windows)]
        {
            #[link(name = "kernel32")]
            unsafe extern "system" {
                fn SetErrorMode(mode: u32) -> u32;
            }
            // The mode is inherited by the native test processes.
            unsafe {
                SetErrorMode(0x8003);
            }
        }
    }

    #[test]
    fn launches_generator() {
        if std::env::var_os("CHOREO_SERVER_HOST_SMOKE").is_none() {
            eprintln!("Skipping generator smoke test: native binaries are not configured");
            return;
        }
        suppress_crash_dialogs();
        let generator = executable("generator", "CHOREO_GENERATOR_BIN")
            .expect("generator executable path should be available");
        let mut command = std::process::Command::new(generator);
        command.arg("--version");
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            command.creation_flags(0x08000000);
        }
        let result = command.output().expect("generator should start");
        assert!(
            result.status.success(),
            "generator startup failed: {}",
            String::from_utf8_lossy(&result.stderr)
        );
    }

    #[test]
    fn launches_server_and_serves_session_status() {
        if std::env::var_os("CHOREO_SERVER_HOST_SMOKE").is_none() {
            eprintln!("Skipping server host smoke test: native binaries are not configured");
            return;
        }
        suppress_crash_dialogs();
        let runtime_dir = std::env::current_dir().expect("working directory should be available");
        let host = ServerHost::start(None, &runtime_dir).expect("native server should start");
        let address = host.url.strip_prefix("http://").expect("HTTP server URL");
        let mut connection = TcpStream::connect(address).expect("server should accept connections");
        connection
            .set_read_timeout(Some(Duration::from_secs(10)))
            .expect("socket timeout should be set");
        write!(
            connection,
            "GET /api/v1/session/status HTTP/1.1\r\nHost: {address}\r\nOrigin: http://tauri.localhost\r\nConnection: close\r\n\r\n"
        )
        .expect("status request should be sent");
        let mut response = String::new();
        connection
            .read_to_string(&mut response)
            .expect("status response should complete");
        assert!(
            response.starts_with("HTTP/1.1 200"),
            "desktop origin should be allowed: {response}"
        );
        assert!(
            response.contains("\"open\":false"),
            "new server should start without an open session: {response}"
        );
    }
}
