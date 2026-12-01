use std::path::Path;

use crate::diagnostics::{create_snapshot_diagnostic_file, get_log_lines};

#[tauri::command]
pub async fn open_in_explorer(path: String) -> Result<(), String> {
    open::that(path).map_err(|error| {
        let error = format!("IO error: {error}");
        tracing::debug!("{error}");
        error.replace(['"', '\\'], "")
    })
}

#[tauri::command]
pub fn relative_codegen_folder(
    project_directory: String,
    folder: String,
) -> Result<String, String> {
    let project_directory = Path::new(&project_directory);
    let folder = Path::new(&folder);
    if !project_directory.is_absolute() || !folder.is_absolute() {
        return Err("Project and code generation directories must be absolute paths.".into());
    }
    let relative = pathdiff::diff_paths(folder, project_directory)
        .ok_or("The selected directory cannot be expressed relative to the project directory.")?;
    if relative.as_os_str().is_empty() {
        return Ok(".".into());
    }
    relative
        .to_str()
        .map(str::to_owned)
        .ok_or_else(|| "The selected directory is not valid Unicode.".into())
}

#[tauri::command]
pub fn open_snapshot_diagnostic_file(
    project: serde_json::Value,
    trajectories: Vec<serde_json::Value>,
) -> Result<(), String> {
    let logs = get_log_lines(dirs::data_local_dir().map(|dir| dir.join("choreo/log")));
    let path = create_snapshot_diagnostic_file(project, trajectories, logs)
        .map_err(|error| format!("Cannot create diagnostic report: {error}"))?;
    let parent = path.parent().ok_or_else(|| {
        format!(
            "Diagnostic report saved to {}, but its folder is unavailable",
            path.display()
        )
    })?;
    open::that(parent).map_err(|error| {
        format!(
            "Diagnostic report saved to {}, but its folder could not be opened: {error}",
            path.display()
        )
    })
}

#[cfg(test)]
mod codegen_folder_tests {
    use std::path::Path;

    use super::relative_codegen_folder;

    #[test]
    fn folder_is_relative_to_project_directory() {
        let root = std::env::temp_dir();
        let project = root.join("deploy");
        let folder = root.join("src").join("main").join("java");
        let relative = relative_codegen_folder(
            project.to_str().expect("project path is Unicode").into(),
            folder.to_str().expect("folder path is Unicode").into(),
        )
        .expect("compute relative folder");
        assert_eq!(
            Path::new(&relative),
            Path::new("..").join("src").join("main").join("java")
        );
    }

    #[test]
    fn same_directory_has_nonempty_relative_root() {
        let root = std::env::temp_dir();
        let path = root.to_str().expect("path is Unicode");
        assert_eq!(
            relative_codegen_folder(path.into(), path.into()).unwrap(),
            "."
        );
    }

    #[test]
    fn relative_input_paths_are_rejected() {
        let root = std::env::temp_dir();
        let path = root.to_str().expect("path is Unicode");
        assert!(relative_codegen_folder(path.into(), "relative".into()).is_err());
    }
}
