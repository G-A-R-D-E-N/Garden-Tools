use fo4ide_host::dialogs::FileDialogs;

pub struct NativeDialogs;

impl FileDialogs for NativeDialogs {
    fn supported(&self) -> bool {
        cfg!(any(target_os = "windows", target_os = "linux"))
    }

    fn pick_folder(
        &self,
        title: Option<&str>,
        initial_dir: Option<&str>,
    ) -> Result<Option<String>, String> {
        run_native_folder_picker(title, initial_dir)
    }

    fn pick_file(
        &self,
        title: Option<&str>,
        filter: Option<&str>,
        initial_path: Option<&str>,
    ) -> Result<Option<String>, String> {
        run_native_file_picker(title, filter, initial_path, false)
    }

    fn pick_save(
        &self,
        title: Option<&str>,
        filter: Option<&str>,
        initial_path: Option<&str>,
    ) -> Result<Option<String>, String> {
        run_native_file_picker(title, filter, initial_path, true)
    }
}

pub(crate) fn normalize_picker_output(raw: &str) -> Option<String> {
    let path = raw.trim_end_matches(['\r', '\n']);
    if path.trim().is_empty() {
        None
    } else {
        Some(path.to_string())
    }
}

#[cfg(target_os = "windows")]
pub(crate) fn run_native_folder_picker(
    title: Option<&str>,
    initial_dir: Option<&str>,
) -> Result<Option<String>, String> {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    let script = concat!(
        "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; ",
        "Add-Type -AssemblyName System.Windows.Forms; ",
        "$dlg = New-Object System.Windows.Forms.FolderBrowserDialog; ",
        "$dlg.ShowNewFolderButton = $true; ",
        "if ($env:FO4IDE_PICK_TITLE) { $dlg.Description = $env:FO4IDE_PICK_TITLE; $dlg.UseDescriptionForTitle = $true }; ",
        "if ($env:FO4IDE_PICK_INITIAL_DIR -and (Test-Path -LiteralPath $env:FO4IDE_PICK_INITIAL_DIR)) { $dlg.SelectedPath = $env:FO4IDE_PICK_INITIAL_DIR }; ",
        "if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) { [Console]::Out.Write($dlg.SelectedPath) }"
    );
    let mut cmd = std::process::Command::new("powershell.exe");
    cmd.args(["-NoProfile", "-NonInteractive", "-STA", "-Command", script])
        .creation_flags(CREATE_NO_WINDOW)
        .env("FO4IDE_PICK_TITLE", title.unwrap_or(""))
        .env("FO4IDE_PICK_INITIAL_DIR", initial_dir.unwrap_or("").replace('/', "\\"));
    let output = cmd
        .output()
        .map_err(|err| format!("Failed to launch folder picker: {err}"))?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        return Err(format!("Folder picker failed: {}", stderr.trim()));
    }
    Ok(normalize_picker_output(&String::from_utf8_lossy(&output.stdout)))
}

#[cfg(target_os = "linux")]
pub(crate) fn run_native_folder_picker(
    title: Option<&str>,
    initial_dir: Option<&str>,
) -> Result<Option<String>, String> {
    let mut zenity = std::process::Command::new("zenity");
    zenity.args(["--file-selection", "--directory"]);
    if let Some(t) = title.filter(|s| !s.trim().is_empty()) {
        zenity.arg(format!("--title={t}"));
    }
    if let Some(dir) = initial_dir.filter(|s| !s.trim().is_empty()) {
        zenity.arg(format!("--filename={}/", dir.trim_end_matches('/')));
    }
    match zenity.output() {
        Ok(out) if out.status.success() => {
            return Ok(normalize_picker_output(&String::from_utf8_lossy(&out.stdout)));
        }
        Ok(out) if out.status.code() == Some(1) => return Ok(None),
        Ok(_) | Err(_) => {}
    }

    let mut kdialog = std::process::Command::new("kdialog");
    kdialog.arg("--getexistingdirectory");
    kdialog.arg(initial_dir.unwrap_or("."));
    if let Some(t) = title.filter(|s| !s.trim().is_empty()) {
        kdialog.args(["--title", t]);
    }
    let out = kdialog
        .output()
        .map_err(|err| format!("No supported Linux folder picker (zenity/kdialog) available: {err}"))?;
    linux_picker_result(&out)
}

#[cfg(target_os = "linux")]
fn linux_picker_result(out: &std::process::Output) -> Result<Option<String>, String> {
    if out.status.success() {
        Ok(normalize_picker_output(&String::from_utf8_lossy(&out.stdout)))
    } else if out.status.code() == Some(1) {
        Ok(None)
    } else {
        let stderr = String::from_utf8_lossy(&out.stderr);
        Err(format!("Picker failed ({}): {}", out.status, stderr.trim()))
    }
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
pub(crate) fn run_native_folder_picker(
    _title: Option<&str>,
    _initial_dir: Option<&str>,
) -> Result<Option<String>, String> {
    Err("Native folder picker is not supported on this platform".to_string())
}

#[cfg(target_os = "windows")]
fn run_native_file_picker(
    title: Option<&str>,
    filter: Option<&str>,
    initial_path: Option<&str>,
    save: bool,
) -> Result<Option<String>, String> {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    let dialog_type = if save {
        "System.Windows.Forms.SaveFileDialog"
    } else {
        "System.Windows.Forms.OpenFileDialog"
    };
    let script = format!(
        "[Console]::OutputEncoding = [System.Text.Encoding]::UTF8; \
         Add-Type -AssemblyName System.Windows.Forms; \
         $dlg = New-Object {dialog_type}; \
         if ($env:FO4IDE_PICK_TITLE) {{ $dlg.Title = $env:FO4IDE_PICK_TITLE }}; \
         if ($env:FO4IDE_PICK_FILTER) {{ $dlg.Filter = $env:FO4IDE_PICK_FILTER }} else {{ $dlg.Filter = 'All files|*.*' }}; \
         if ($env:FO4IDE_PICK_INITIAL_PATH -and (Test-Path -LiteralPath $env:FO4IDE_PICK_INITIAL_PATH)) {{ $dlg.FileName = $env:FO4IDE_PICK_INITIAL_PATH }}; \
         if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {{ [Console]::Out.Write($dlg.FileName) }}"
    );
    let output = std::process::Command::new("powershell.exe")
        .args(["-NoProfile", "-NonInteractive", "-STA", "-Command", &script])
        .creation_flags(CREATE_NO_WINDOW)
        .env("FO4IDE_PICK_TITLE", title.unwrap_or(""))
        .env("FO4IDE_PICK_FILTER", filter.unwrap_or(""))
        .env("FO4IDE_PICK_INITIAL_PATH", initial_path.unwrap_or("").replace('/', "\\"))
        .output()
        .map_err(|err| format!("Failed to launch file picker: {err}"))?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        return Err(format!("File picker failed: {}", stderr.trim()));
    }
    Ok(normalize_picker_output(&String::from_utf8_lossy(&output.stdout)))
}

#[cfg(target_os = "linux")]
fn run_native_file_picker(
    title: Option<&str>,
    filter: Option<&str>,
    initial_path: Option<&str>,
    save: bool,
) -> Result<Option<String>, String> {
    let mut zenity = std::process::Command::new("zenity");
    zenity.arg("--file-selection");
    if save {
        zenity.args(["--save", "--confirm-overwrite"]);
    }
    if let Some(t) = title.filter(|s| !s.trim().is_empty()) {
        zenity.arg(format!("--title={t}"));
    }
    if let Some(path) = initial_path.filter(|s| !s.trim().is_empty()) {
        zenity.arg(format!("--filename={path}"));
    }
    let parts: Vec<&str> = filter.unwrap_or("").split('|').collect();
    for pair in parts.chunks_exact(2) {
        zenity.arg(zenity_file_filter(pair[0], pair[1]));
    }
    let out = zenity
        .output()
        .map_err(|err| format!("No supported Linux file picker (zenity) available: {err}"))?;
    linux_picker_result(&out)
}

#[cfg(any(target_os = "linux", test))]
fn zenity_file_filter(label: &str, patterns: &str) -> String {
    let globs: Vec<&str> = patterns
        .split(';')
        .map(|glob| if glob == "*.*" { "*" } else { glob })
        .collect();
    format!("--file-filter={label} | {}", globs.join(" "))
}

#[cfg(not(any(target_os = "windows", target_os = "linux")))]
fn run_native_file_picker(
    _title: Option<&str>,
    _filter: Option<&str>,
    _initial_path: Option<&str>,
    _save: bool,
) -> Result<Option<String>, String> {
    Err("Native file picker is not supported on this platform".to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn zenity_filter_translates_the_all_files_pattern() {
        assert_eq!(zenity_file_filter("All files", "*.*"), "--file-filter=All files | *");
        assert_eq!(zenity_file_filter("Plugins", "*.esp;*.esm"), "--file-filter=Plugins | *.esp *.esm");
    }

    #[test]
    fn normalize_picker_output_keeps_spaces_and_handles_empty() {
        assert_eq!(normalize_picker_output("  \r\n "), None);
        assert_eq!(
            normalize_picker_output("C:\\Games\\ModOrganizer\r\n"),
            Some("C:\\Games\\ModOrganizer".to_string())
        );
        assert_eq!(
            normalize_picker_output("/home/me/My Mod .esp\n"),
            Some("/home/me/My Mod .esp".to_string())
        );
    }
}
