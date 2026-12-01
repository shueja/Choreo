import {
  Description,
  ContentCopy,
  FolderOpen,
  NoteAddOutlined,
  OpenInBrowser,
  Save,
  Settings
} from "@mui/icons-material";
import {
  Divider,
  Drawer,
  IconButton,
  List,
  ListItemButton,
  ListItemIcon,
  ListItemText,
  Tooltip
} from "@mui/material";
import MenuIcon from "@mui/icons-material/Menu";
import { version } from "../package.json";
import styles from "./ServerAppMenu.module.css";

interface Props {
  open: boolean;
  projectName: string;
  dirty: boolean;
  persistenceBlocked: boolean;
  projectDirectory: string | null;
  onClose: () => void;
  onOpenProject: () => void;
  onSaveProject: () => void;
  onSaveProjectAs: () => void;
  onNewProject: () => void;
  onDocumentSettings: () => void;
  onExportDiagnosticReport: () => void;
  onCopyProjectDirectory: () => void;
  onOpenProjectDirectory: () => void;
}

export default function ServerAppMenu({
  open,
  projectName,
  dirty,
  persistenceBlocked,
  projectDirectory,
  onClose,
  onOpenProject,
  onSaveProject,
  onSaveProjectAs,
  onNewProject,
  onDocumentSettings,
  onExportDiagnosticReport,
  onCopyProjectDirectory,
  onOpenProjectDirectory
}: Props) {
  function run(action: () => void) {
    onClose();
    action();
  }

  return (
    <Drawer anchor="left" open={open} onClose={onClose}>
      <div className={styles.drawer}>
        <header className={styles.header}>
          <Tooltip title="Close main menu">
            <IconButton aria-label="Close main menu" onClick={onClose}>
              <MenuIcon />
            </IconButton>
          </Tooltip>
          <strong>Choreo v{version}</strong>
        </header>
        <div className={styles.projectName}>{projectName}</div>
        <List disablePadding>
          <ListItemButton onClick={() => run(onDocumentSettings)}>
            <ListItemIcon>
              <Settings />
            </ListItemIcon>
            <ListItemText primary="Document Settings" />
          </ListItemButton>
          <ListItemButton onClick={() => run(onOpenProject)}>
            <ListItemIcon>
              <OpenInBrowser />
            </ListItemIcon>
            <ListItemText primary="Open Project" />
          </ListItemButton>
          <ListItemButton onClick={() => run(onSaveProject)}>
            <ListItemIcon>
              <Save />
            </ListItemIcon>
            <ListItemText primary="Save Project" />
          </ListItemButton>
          <ListItemButton onClick={() => run(onSaveProjectAs)}>
            <ListItemIcon>
              <Save />
            </ListItemIcon>
            <ListItemText primary="Save Project As" />
          </ListItemButton>
          <ListItemButton onClick={() => run(onNewProject)}>
            <ListItemIcon>
              <NoteAddOutlined />
            </ListItemIcon>
            <ListItemText primary="New Project" />
          </ListItemButton>
          <ListItemButton onClick={() => run(onExportDiagnosticReport)}>
            <ListItemIcon>
              <Description />
            </ListItemIcon>
            <ListItemText primary="Export Diagnostic Report" />
          </ListItemButton>
          <Divider />
          <div className={styles.status}>
            <Description fontSize="small" />
            {persistenceBlocked
              ? "Saving failed"
              : !projectDirectory
                ? "Project not saved"
                : dirty
                  ? "Project has unsaved changes"
                  : "All changes saved"}
          </div>
          {projectDirectory && (
            <div className={styles.projectDirectory}>
              <div className={styles.directoryHeader}>
                <span>Project saved at</span>
                <div>
                  <Tooltip title="Copy project directory">
                    <IconButton
                      aria-label="Copy project directory"
                      size="small"
                      onClick={() => run(onCopyProjectDirectory)}
                    >
                      <ContentCopy fontSize="small" />
                    </IconButton>
                  </Tooltip>
                  <Tooltip title="Open project directory">
                    <IconButton
                      aria-label="Open project directory"
                      size="small"
                      onClick={() => run(onOpenProjectDirectory)}
                    >
                      <FolderOpen fontSize="small" />
                    </IconButton>
                  </Tooltip>
                </div>
              </div>
              <div className={styles.directoryPath}>{projectDirectory}</div>
            </div>
          )}
        </List>
      </div>
    </Drawer>
  );
}
