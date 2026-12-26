//! The installed load order a save's plugin list is checked against.

use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::{RadicleLibrary, RadicleOfficialTable};

use crate::app_interop::{
    data_plugins_txt_candidates, extract_mo2_profile, resolve_data_dir, select_active_data_plugins,
};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

pub(crate) struct Reference {
    /// What was read, in words for the user.
    pub(crate) source: String,
    /// Plugin file names the game would load.
    pub(crate) names: Vec<String>,
}

/// The MO2 instance loaded in the workbench, else the one in Settings, else the Data folder. `Err` says why
/// there is nothing to compare against.
pub(crate) fn resolve(
    lib: &RadicleLibrary,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
) -> Result<Reference, String> {
    let (instance, profile, loaded_folder) = {
        let state = runtime.env_state.read().expect("env_state lock poisoned");
        (state.instance_path.clone(), state.profile.clone(), state.data_folder.clone())
    };
    let (mo2_setting, data_setting, game_setting) = {
        let s = settings.read().expect("settings lock poisoned");
        (s.mo2_instance_path.trim().to_string(), s.data_folder.clone(), s.fallout4_path.clone())
    };
    if !instance.is_empty() {
        return from_mo2(lib, Path::new(&instance), Some(profile).filter(|p| !p.is_empty()));
    }
    if !mo2_setting.is_empty() {
        return from_mo2(lib, Path::new(&mo2_setting), None);
    }
    let data_dir = resolve_data_dir(&loaded_folder, &data_setting, &game_setting).map_err(|_| {
        "No MO2 instance or Data folder is set. Load one, or set it in Settings.".to_string()
    })?;
    from_data_folder(lib, &data_dir)
}

fn from_mo2(lib: &RadicleLibrary, instance: &Path, profile: Option<String>) -> Result<Reference, String> {
    let fail = |e: radicle_ffi::RadicleError| format!("The MO2 instance {} could not be read: {e}", instance.display());
    let profile = match profile {
        Some(profile) => Some(profile),
        None => extract_mo2_profile(&lib.mo2_instance_read(instance).map_err(fail)?),
    };
    let paths = lib
        .mo2_active_plugin_paths(instance, profile.as_deref(), RadicleOfficialTable::OgNg)
        .map_err(fail)?;
    Ok(Reference {
        source: format!("MO2 profile {}", profile.unwrap_or_default()),
        names: file_names(paths.into_iter().map(PathBuf::from)),
    })
}

/// The list `find_ccc_file` would pick, from one read of the folder that fails on what it cannot look up.
fn game_ccc_file(game_dir: &Path) -> std::io::Result<Option<PathBuf>> {
    let mut matches = Vec::new();
    for entry in fs::read_dir(game_dir)? {
        let path = entry?.path();
        if !path.extension().is_some_and(|ext| ext.eq_ignore_ascii_case("ccc")) {
            continue;
        }
        match fs::metadata(&path) {
            Ok(found) if found.is_file() => matches.push(path),
            Ok(_) => {}
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
            Err(e) => return Err(e),
        }
    }
    matches.sort();
    Ok(matches.into_iter().next())
}

/// The first list that is there. Fails on one it cannot look up, so that a later list does not stand in for it.
fn first_plugin_list(candidates: Vec<PathBuf>) -> Result<Option<PathBuf>, String> {
    for list in candidates {
        match fs::metadata(&list) {
            Ok(found) if found.is_file() => return Ok(Some(list)),
            Ok(_) => {}
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
            Err(e) => return Err(format!("The plugin list {} cannot be read: {e}", list.display())),
        }
    }
    Ok(None)
}

fn from_data_folder(lib: &RadicleLibrary, data_dir: &Path) -> Result<Reference, String> {
    let shown = data_dir.display();
    let ccc = match data_dir.parent().filter(|p| !p.as_os_str().is_empty()) {
        Some(game_dir) => game_ccc_file(game_dir)
            .map_err(|e| format!("The game folder {} cannot be read: {e}", game_dir.display()))?,
        None => None,
    };
    let list = first_plugin_list(data_plugins_txt_candidates(data_dir, ccc.as_deref()))?
        .ok_or_else(|| format!("No plugins.txt was found for the Data folder {shown}."))?;
    let assembly = lib
        .load_order_assemble(data_dir, Some(&list), ccc.as_deref(), RadicleOfficialTable::OgNg)
        .map_err(|e| format!("The load order of {shown} could not be read: {e}"))?;
    if assembly.failed {
        return Err(format!("The load order of {shown} could not be assembled: {}", assembly.findings.join("; ")));
    }
    // A plugin whose header cannot be read, or which is empty, is left out of the rows and would read as missing.
    for (kind, problem) in [("unreadable_header\t", "could not be read"), ("empty_file\t", "is an empty file")] {
        if let Some(finding) = assembly.findings.iter().find(|f| f.starts_with(kind)) {
            let name = finding.split('\t').nth(1).unwrap_or_default();
            return Err(format!("The load order of {shown} is incomplete: {name} {problem}."));
        }
    }
    let (active, unreadable) = select_active_data_plugins(data_dir, &assembly.rows);
    if unreadable > 0 {
        return Err(format!(
            "The load order of {shown} is incomplete: {unreadable} active plugin(s) could not be read."
        ));
    }
    Ok(Reference {
        source: format!("Data folder {shown}"),
        names: file_names(active.into_iter()),
    })
}

fn file_names(paths: impl Iterator<Item = PathBuf>) -> Vec<String> {
    paths.filter_map(|p| p.file_name().map(|n| n.to_string_lossy().into_owned())).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Regression: a load order read from the wrong place, or made up where there is none, shows installed mods as
    /// missing and the cleaner removes their data.
    #[test]
    fn resolve_reads_the_installed_load_order_and_says_when_it_cannot() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let lib = runtime.library.as_ref().expect("RADICLE_DLL_PATH must load");
        let root = tempfile::tempdir().unwrap();
        let write = |relative: &str, text: &str| {
            let path = root.path().join(relative);
            fs::create_dir_all(path.parent().unwrap()).unwrap();
            fs::write(path, text).unwrap();
        };
        write("mo2/ModOrganizer.ini", "selected_profile=Test\n");
        write("mo2/profiles/Test/modlist.txt", "+Mod\n");
        write("mo2/profiles/Test/plugins.txt", "*Ex.esp\nOff.esp\n*Tiny.esl\n");
        write("mo2/Stock Game/Data/Fallout4.esm", "");
        write("mo2/mods/Mod/Ex.esp", "");
        write("mo2/mods/Mod/Off.esp", "");
        write("mo2/mods/Mod/Tiny.esl", "");
        let mo2 = root.path().join("mo2").to_string_lossy().into_owned();
        let settings = Arc::new(RwLock::new(Settings { mo2_instance_path: mo2.clone(), ..Settings::default() }));

        let found = resolve(lib, &runtime, &settings).unwrap();
        assert_eq!(found.source, "MO2 profile Test");
        assert_eq!(found.names, ["Fallout4.esm", "Ex.esp", "Tiny.esl"]);

        settings.write().unwrap().mo2_instance_path = root.path().join("gone").to_string_lossy().into_owned();
        let problem = resolve(lib, &runtime, &settings).err().unwrap();
        assert!(problem.contains("could not be read"), "{problem}");

        runtime.env_state.write().unwrap().instance_path = mo2;
        assert_eq!(resolve(lib, &runtime, &settings).unwrap().source, "MO2 profile Test");

        runtime.env_state.write().unwrap().instance_path.clear();
        let data = root.path().join("SaveRefNoMo2/Data");
        fs::create_dir_all(&data).unwrap();
        for name in ["Fallout4.esm", "Loose.esp"] {
            lib.make_empty_plugin(name).unwrap().write_file(&data.join(name)).unwrap();
        }
        {
            let mut s = settings.write().unwrap();
            s.mo2_instance_path.clear();
            s.data_folder = data.to_string_lossy().into_owned();
        }
        let problem = resolve(lib, &runtime, &settings).err().unwrap();
        assert!(problem.contains("No plugins.txt"), "{problem}");

        fs::write(data.join("plugins.txt"), "*Loose.esp\n").unwrap();
        assert_eq!(resolve(lib, &runtime, &settings).unwrap().names, ["Fallout4.esm", "Loose.esp"]);

        fs::write(data.join("Broken.esp"), "x").unwrap();
        let problem = resolve(lib, &runtime, &settings).err().unwrap();
        assert!(problem.contains("Broken.esp could not be read"), "{problem}");
        fs::remove_file(data.join("Broken.esp")).unwrap();

        fs::write(data.join("Loose.esp"), "").unwrap();
        let problem = resolve(lib, &runtime, &settings).err().unwrap();
        assert!(problem.contains("Loose.esp is an empty file"), "{problem}");
        lib.make_empty_plugin("Loose.esp").unwrap().write_file(&data.join("Loose.esp")).unwrap();

        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            let game = data.parent().unwrap();
            let set = |mode| fs::set_permissions(game, fs::Permissions::from_mode(mode)).unwrap();
            set(0o111);
            // Root can still list the folder.
            let blocked = fs::read_dir(game).is_err();
            let result = resolve(lib, &runtime, &settings);
            set(0o755);
            if blocked {
                let problem = result.err().unwrap();
                assert!(problem.contains("cannot be read"), "{problem}");
            }

            // A Creation Club list that cannot be looked up must stop the check, not be passed over.
            let ccc = game.join("Loop.ccc");
            std::os::unix::fs::symlink(&ccc, &ccc).unwrap();
            let problem = resolve(lib, &runtime, &settings).err().unwrap();
            assert!(problem.contains("cannot be read"), "{problem}");
            fs::remove_file(&ccc).unwrap();

            // A list that cannot be looked up must not give way to the one in local app data.
            let list = data.join("plugins.txt");
            fs::remove_file(&list).unwrap();
            std::os::unix::fs::symlink(&list, &list).unwrap();
            let problem = resolve(lib, &runtime, &settings).err().unwrap();
            assert!(problem.contains("cannot be read"), "{problem}");
        }
    }

    /// Regression: a preferred plugin list that cannot be looked up gives way to a later one with other rows.
    #[cfg(unix)]
    #[test]
    fn a_list_that_cannot_be_looked_up_does_not_give_way_to_a_later_one() {
        let root = tempfile::tempdir().unwrap();
        let first = root.path().join("first.txt");
        let second = root.path().join("second.txt");
        fs::write(&second, "").unwrap();
        assert_eq!(first_plugin_list(vec![first.clone(), second.clone()]), Ok(Some(second.clone())));
        std::os::unix::fs::symlink(&first, &first).unwrap();
        let problem = first_plugin_list(vec![first, second]).unwrap_err();
        assert!(problem.contains("cannot be read"), "{problem}");
    }
}
