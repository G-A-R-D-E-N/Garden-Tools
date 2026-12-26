use std::sync::atomic::{AtomicU32, Ordering};

use tauri::webview::{NewWindowFeatures, NewWindowResponse, WebviewWindowBuilder};
use tauri::{AppHandle, Manager, Url, WebviewUrl, WebviewWindow, WindowEvent, Wry};

use crate::external::open_link;

// Invariant: capabilities/popout.json grants permissions by this prefix.
const LABEL_PREFIX: &str = "popout-";

static NEXT_WINDOW: AtomicU32 = AtomicU32::new(1);

fn app_url(dev_url: Option<&Url>) -> Url {
    dev_url.cloned().unwrap_or_else(|| {
        let address = if cfg!(windows) {
            "http://tauri.localhost/"
        } else {
            "tauri://localhost/"
        };
        Url::parse(address).expect("the app address is valid")
    })
}

// Invariant: a pop-out can call the host, so nothing from another origin may load in it.
fn is_app_page(url: &Url, app_url: &Url) -> bool {
    url.scheme() == app_url.scheme()
        && url.host_str() == app_url.host_str()
        && url.port_or_known_default() == app_url.port_or_known_default()
}

// The new window starts empty; the webview then moves it to the requested page.
fn popout_may_load(url: &Url, app_url: &Url) -> bool {
    if url.scheme() == "blob" {
        // A `blob:` path is the address of the page that made it; exports download through one.
        return Url::parse(url.path()).is_ok_and(|inner| is_app_page(&inner, app_url));
    }
    url.as_str() == "about:blank" || is_app_page(url, app_url)
}

pub(crate) fn handle_new_window(
    app: &AppHandle,
    opener: &str,
    dev_url: Option<&Url>,
    url: &Url,
    features: NewWindowFeatures,
) -> NewWindowResponse<Wry> {
    if !is_app_page(url, &app_url(dev_url)) {
        open_link(url, dev_url);
        return NewWindowResponse::Deny;
    }
    match build_popout(app, dev_url, features) {
        Ok(window) => NewWindowResponse::Create { window },
        Err(err) => {
            tracing::warn!("Failed to open a pop-out window: {err}");
            report_failure(app, opener);
            NewWindowResponse::Deny
        }
    }
}

// Constraint: on Windows a denied `window.open` still returns a window object, so the page cannot tell.
fn report_failure(app: &AppHandle, opener: &str) {
    if !cfg!(windows) {
        return;
    }
    let Some(window) = app.get_webview_window(opener) else {
        return;
    };
    if let Err(err) = window.eval("window.alert('FO4IDE could not open the new window.')") {
        tracing::warn!("Failed to report the pop-out failure: {err}");
    }
}

fn build_popout(
    app: &AppHandle,
    dev_url: Option<&Url>,
    features: NewWindowFeatures,
) -> tauri::Result<WebviewWindow> {
    let label = format!(
        "{LABEL_PREFIX}{}",
        NEXT_WINDOW.fetch_add(1, Ordering::Relaxed)
    );
    let blank = Url::parse("about:blank").expect("about:blank is valid");
    let pages = app_url(dev_url);
    let handle = app.clone();
    let opener = label.clone();
    let opener_dev_url = dev_url.cloned();
    let navigation_dev_url = dev_url.cloned();
    WebviewWindowBuilder::new(app, label, WebviewUrl::External(blank))
        .title("FO4IDE")
        .inner_size(1100.0, 760.0)
        .min_inner_size(640.0, 420.0)
        // Invariant: must use the opener's webview environment; a requested size overrides the default.
        .window_features(features)
        .on_new_window(move |url, features| {
            handle_new_window(&handle, &opener, opener_dev_url.as_ref(), &url, features)
        })
        .on_navigation(move |url| {
            let stays = popout_may_load(url, &pages);
            if !stays {
                open_link(url, navigation_dev_url.as_ref());
            }
            stays
        })
        .build()
}

// The main window owns the unsaved-edit prompt, so no other window may outlive it.
pub(crate) fn close_popouts_with(main: &WebviewWindow) {
    let app = main.app_handle().clone();
    main.on_window_event(move |event| {
        if !matches!(event, WindowEvent::Destroyed) {
            return;
        }
        for (label, window) in app.webview_windows() {
            if label.starts_with(LABEL_PREFIX) {
                if let Err(err) = window.destroy() {
                    tracing::warn!("Failed to close {label}: {err}");
                }
            }
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::Value;

    fn url(address: &str) -> Url {
        Url::parse(address).unwrap()
    }

    // Regression: a remote or look-alike page is loaded in a window that can call the host.
    #[test]
    fn only_the_apps_own_origin_loads_in_a_popout() {
        let app = url("http://tauri.localhost/");
        assert!(popout_may_load(
            &url("http://tauri.localhost/#/popout/cell-viewport?t=token"),
            &app
        ));
        assert!(popout_may_load(&url("about:blank"), &app));
        // Regression: an export in a secondary workspace saves nothing on WebKitGTK.
        assert!(popout_may_load(
            &url("blob:http://tauri.localhost/1f0e"),
            &app
        ));
        for address in [
            "https://example.com/",
            "http://tauri.localhost.example.com/",
            "http://tauri.localhost:8080/",
            "https://tauri.localhost/",
            "http://localhost:5173/",
            "file:///C:/Windows/win.ini",
            "data:text/html,x",
            "blob:https://example.com/1f0e",
        ] {
            assert!(!popout_may_load(&url(address), &app), "{address}");
        }
        let dev = url("http://localhost:5173");
        assert!(is_app_page(
            &url("http://localhost:5173/#/popout/cell"),
            &dev
        ));
        assert!(!is_app_page(&url("http://localhost:8080/"), &dev));
    }

    // Regression: `Url::origin` is opaque for `tauri://`, which would deny every pop-out off Windows.
    #[test]
    fn the_custom_scheme_app_origin_matches_itself() {
        let app = url("tauri://localhost/");
        assert!(is_app_page(
            &url("tauri://localhost/#/popout/hkx-viewport"),
            &app
        ));
        assert!(!is_app_page(&url("tauri://elsewhere/"), &app));
    }

    // Regression: a pop-out has no permissions (it cannot close or receive host events), or `main` widens.
    #[test]
    fn popouts_get_their_own_narrow_capability() {
        let popout: Value =
            serde_json::from_str(include_str!("../capabilities/popout.json")).unwrap();
        assert_eq!(
            popout["windows"],
            serde_json::json!([format!("{LABEL_PREFIX}*")])
        );
        assert_eq!(
            popout["permissions"],
            serde_json::json!([
                "core:event:default",
                "core:window:allow-close",
                "core:window:allow-destroy"
            ])
        );
        let main: Value =
            serde_json::from_str(include_str!("../capabilities/default.json")).unwrap();
        assert_eq!(main["windows"], serde_json::json!(["main"]));
    }
}
