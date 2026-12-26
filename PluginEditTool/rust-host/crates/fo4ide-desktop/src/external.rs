use tauri::webview::WebviewWindowBuilder;
use tauri::Url;

use crate::popout;

// Invariant: only http, https and mailto reach the OS; it would also run a file path or any other registered protocol.
fn browser_target(url: &Url, dev_url: Option<&Url>) -> Option<String> {
    let external = match url.scheme() {
        "mailto" => true,
        "http" | "https" => {
            let app_page = url.host_str() == Some("tauri.localhost");
            let dev_page = dev_url.is_some_and(|dev| dev.origin() == url.origin());
            !app_page && !dev_page
        }
        _ => false,
    };
    // Invariant: no raw `"`, which could end the quoting on a protocol handler's command line.
    external.then(|| url.as_str().replace('"', "%22"))
}

#[cfg(target_os = "windows")]
pub(crate) fn open_in_browser(target: &str) -> Result<(), String> {
    use std::ffi::c_void;
    use std::ptr::{null, null_mut};

    const SW_SHOWNORMAL: i32 = 1;

    #[link(name = "shell32")]
    extern "system" {
        fn ShellExecuteW(
            window: *mut c_void,
            operation: *const u16,
            file: *const u16,
            parameters: *const u16,
            directory: *const u16,
            show_command: i32,
        ) -> isize;
    }
    #[link(name = "ole32")]
    extern "system" {
        fn CoInitializeEx(reserved: *mut c_void, flags: u32) -> i32;
        fn CoUninitialize();
    }
    const COINIT_APARTMENTTHREADED: u32 = 0x2;
    const COINIT_DISABLE_OLE1DDE: u32 = 0x4;

    let wide = |text: &str| text.encode_utf16().chain(Some(0)).collect::<Vec<u16>>();
    let operation = wide("open");
    let file = wide(target);
    // SAFETY: the reserved pointer must be null; a failure here is not matched by CoUninitialize.
    let com = unsafe {
        CoInitializeEx(
            null_mut(),
            COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE,
        )
    };
    // SAFETY: both strings are NUL-terminated and outlive the call; the other pointers may be null.
    let result = unsafe {
        ShellExecuteW(
            null_mut(),
            operation.as_ptr(),
            file.as_ptr(),
            null(),
            null(),
            SW_SHOWNORMAL,
        )
    };
    if com >= 0 {
        // SAFETY: pairs with the successful CoInitializeEx above, on the same thread.
        unsafe { CoUninitialize() };
    }
    if result > 32 {
        Ok(())
    } else {
        Err(format!("Failed to open the browser: shell error {result}"))
    }
}

#[cfg(not(target_os = "windows"))]
pub(crate) fn open_in_browser(target: &str) -> Result<(), String> {
    let launcher = if cfg!(target_os = "macos") {
        "open"
    } else {
        "xdg-open"
    };
    let mut command = std::process::Command::new(launcher);
    command.arg(target);
    launch(command)
}

#[cfg(not(target_os = "windows"))]
fn launch(mut command: std::process::Command) -> Result<(), String> {
    let status = command
        .status()
        .map_err(|err| format!("Failed to open the browser: {err}"))?;
    if status.success() {
        Ok(())
    } else {
        Err(format!("Failed to open the browser: {status}"))
    }
}

// Returns whether the address belongs to the browser, so the app window must not load it.
pub(crate) fn open_link(url: &Url, dev_url: Option<&Url>) -> bool {
    let Some(target) = browser_target(url, dev_url) else {
        return false;
    };
    tauri::async_runtime::spawn_blocking(move || {
        if let Err(err) = open_in_browser(&target) {
            tracing::warn!("{err}");
        }
    });
    true
}

pub(crate) fn build_main_window(app: &tauri::App) -> Result<(), Box<dyn std::error::Error>> {
    let config = app
        .config()
        .app
        .windows
        .iter()
        .find(|window| window.label == "main")
        .ok_or("tauri.conf.json has no `main` window")?;
    let dev_url = if tauri::is_dev() {
        app.config().build.dev_url.clone()
    } else {
        None
    };
    let navigation_dev_url = dev_url.clone();
    let opener = app.handle().clone();
    let main = WebviewWindowBuilder::from_config(app.handle(), config)?
        .on_new_window(move |url, features| {
            popout::handle_new_window(&opener, "main", dev_url.as_ref(), &url, features)
        })
        .on_navigation(move |url| !open_link(url, navigation_dev_url.as_ref()))
        .build()?;
    popout::close_popouts_with(&main);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target(address: &str, dev_url: Option<&str>) -> Option<String> {
        let dev_url = dev_url.map(|dev| Url::parse(dev).unwrap());
        browser_target(&Url::parse(address).unwrap(), dev_url.as_ref())
    }

    // Regression: a model-written or release-feed link makes the OS run a file or an arbitrary protocol.
    #[test]
    fn only_web_and_mail_addresses_reach_the_browser() {
        for address in [
            "https://github.com/G-A-R-D-E-N/Garden-Tools/issues",
            "http://example.com/page?a=1&b=2,3#part",
            "mailto:someone@example.com",
        ] {
            assert_eq!(target(address, None).as_deref(), Some(address));
        }
        for address in [
            "file:///C:/Windows/System32/calc.exe",
            "javascript:alert(1)",
            "data:text/html,x",
            "ms-settings:display",
            "tauri://localhost/index.html",
            "about:blank",
        ] {
            assert_eq!(target(address, None), None, "{address}");
        }
    }

    // Regression: the app's own pages are sent to the system browser, or blocked from loading in the app window.
    #[test]
    fn the_apps_own_pages_stay_out_of_the_browser() {
        assert_eq!(
            target("http://tauri.localhost/#/popout/cell?t=token", None),
            None
        );
        let dev = Some("http://localhost:5173");
        assert_eq!(
            target("http://localhost:5173/#/popout/cell?t=token", dev),
            None
        );
        assert!(target("http://localhost:8080/", dev).is_some());
        assert!(target("http://localhost:5173/", None).is_some());
        assert!(target("http://x.localhost:8000/", None).is_some());
    }

    // Regression: xdg-open reports "no browser" only through its exit status.
    #[cfg(unix)]
    #[test]
    fn a_launcher_that_reports_failure_is_an_error() {
        assert!(launch(std::process::Command::new("true")).is_ok());
        assert!(launch(std::process::Command::new("false")).is_err());
    }

    // Regression: a quote in a link adds arguments to the program that handles it.
    #[test]
    fn a_quote_cannot_reach_the_handler_command_line() {
        assert_eq!(
            target("mailto:a@example.com\"--flag", None).as_deref(),
            Some("mailto:a@example.com%22--flag")
        );
    }
}
