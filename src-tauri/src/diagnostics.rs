use std::{
    fs,
    io::{BufWriter, Write},
    path::{Path, PathBuf},
};

pub fn create_snapshot_diagnostic_file(
    project: serde_json::Value,
    trajectories: Vec<serde_json::Value>,
    logs: Vec<String>,
) -> Result<PathBuf, Box<dyn std::error::Error>> {
    create_snapshot_diagnostic_archive(
        &std::env::temp_dir().join("choreo-diagnostics"),
        &project,
        trajectories,
        &logs,
    )
}

fn create_snapshot_diagnostic_archive(
    dir: &Path,
    project: &serde_json::Value,
    trajectories: Vec<serde_json::Value>,
    logs: &[String],
) -> Result<PathBuf, Box<dyn std::error::Error>> {
    fs::create_dir_all(dir)?;
    let mut file = tempfile::Builder::new()
        .prefix("choreo-diagnostics-")
        .suffix(".zip")
        .tempfile_in(dir)?;
    let writer = BufWriter::new(file.as_file_mut());
    let mut zip = zip::ZipWriter::new(writer);

    let options = zip::write::SimpleFileOptions::default()
        .compression_method(zip::CompressionMethod::Stored)
        .unix_permissions(0o755);

    zip.start_file("project.chor", options)?;
    serde_json::to_writer(&mut zip, project)?;

    for (index, trajectory_file) in trajectories.into_iter().enumerate() {
        zip.start_file(format!("trajectory-{}.traj", index + 1), options)?;
        serde_json::to_writer(&mut zip, &trajectory_file)?;
    }

    zip.start_file("log.txt", options)?;
    for log in logs {
        zip.write_all(log.as_bytes())?;
    }

    zip.finish()?.flush()?;
    let (_, path) = file.keep().map_err(|error| error.error)?;
    Ok(path)
}

pub fn get_log_lines(log_dir: Option<PathBuf>) -> Vec<String> {
    if let Some(dir) = log_dir {
        tracing::debug!("Looking for log files in {:}", dir.display());
        match std::fs::read_dir(dir) {
            Ok(dir_content) => {
                let mut log_files = dir_content
                    .filter_map(|entry| entry.ok())
                    .filter(|entry| entry.file_type().map(|ft| ft.is_file()).unwrap_or(false))
                    .filter(|entry| entry.file_name().to_string_lossy().ends_with(".log"))
                    .collect::<Vec<_>>();
                log_files.sort_by_key(|entry| {
                    entry
                        .metadata()
                        .map(|m| m.modified().unwrap_or(std::time::SystemTime::UNIX_EPOCH))
                        .unwrap_or(std::time::SystemTime::UNIX_EPOCH)
                });
                let log_file = log_files.last().ok_or("File not found error: None");
                match log_file {
                    Ok(log_file) => std::fs::read_to_string(log_file.path())
                        .unwrap_or_else(|e| {
                            tracing::error!("{e}");
                            String::new()
                        })
                        .lines()
                        .map(|line| format!("{line}\n"))
                        .collect::<Vec<String>>(),
                    Err(e) => {
                        tracing::error!("{e}");
                        Vec::new()
                    }
                }
            }
            Err(e) => {
                tracing::error!("{e}");
                Vec::new()
            }
        }
    } else {
        Vec::new()
    }
}

#[cfg(test)]
mod tests {
    use std::{fs::File, io::Read};

    use serde_json::{Value, json};

    use super::create_snapshot_diagnostic_archive;

    fn archive() -> (tempfile::TempDir, zip::ZipArchive<File>) {
        let directory = tempfile::tempdir().expect("create isolated diagnostics directory");
        let path = create_snapshot_diagnostic_archive(
            directory.path(),
            &json!({"name": "Project", "version": 4}),
            vec![json!({"name": "../unsafe", "events": [{"event": {"type": "named", "data": {"name": "Run"}}}]})],
            &["server log\n".to_string()],
        )
        .expect("write diagnostic archive");
        let archive = zip::ZipArchive::new(File::open(path).expect("open archive"))
            .expect("read diagnostic archive");
        (directory, archive)
    }

    fn read_entry(archive: &mut zip::ZipArchive<File>, name: &str) -> String {
        let mut content = String::new();
        archive
            .by_name(name)
            .expect("diagnostic entry exists")
            .read_to_string(&mut content)
            .expect("read diagnostic entry");
        content
    }

    #[test]
    fn snapshot_archive_preserves_project() {
        let (_directory, mut archive) = archive();
        let project: Value =
            serde_json::from_str(&read_entry(&mut archive, "project.chor")).expect("parse project");
        assert_eq!(project, json!({"name": "Project", "version": 4}));
    }

    #[test]
    fn snapshot_archive_preserves_commands_with_safe_entry_names() {
        let (_directory, mut archive) = archive();
        let trajectory: Value =
            serde_json::from_str(&read_entry(&mut archive, "trajectory-1.traj"))
                .expect("parse trajectory");
        assert_eq!(trajectory["name"], "../unsafe");
        assert_eq!(trajectory["events"][0]["event"]["data"]["name"], "Run");
    }

    #[test]
    fn snapshot_archive_includes_logs() {
        let (_directory, mut archive) = archive();
        assert_eq!(read_entry(&mut archive, "log.txt"), "server log\n");
    }
}
