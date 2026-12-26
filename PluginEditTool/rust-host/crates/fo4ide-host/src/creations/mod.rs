//! RPC target (`creations`): reads the public Fallout 4 Creations listing and renders post drafts.

mod client;
mod drafts;
mod images;
mod listing;
#[cfg(test)]
mod tests;

use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::Arc;

use serde_json::{json, Value};

use crate::dialogs::{dialog_result, no_dialogs, FileDialogs};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use client::{ListingClient, ListingTransport, ReqwestListingTransport};
use drafts::DraftKind;
use listing::Creation;

const MAX_PAGE: u64 = 500;
const MAX_TEMPLATE_BYTES: usize = 64 * 1024;
const DRAFT_EXTENSIONS: [&str; 2] = ["md", "wiki"];
const CUTOFF_FILE: &str = "released-since.txt";

pub(crate) struct CreationsTarget {
    client: ListingClient,
    template_dir: PathBuf,
    dialogs: Arc<dyn FileDialogs>,
}

fn template_error(error: std::io::Error) -> RpcError {
    RpcError::new("CreationsTemplateError", format!("Draft template file: {error}"))
}

fn invalid(message: impl Into<String>) -> RpcError {
    RpcError::new("InvalidArgument", message)
}

fn text_arg(args: &[Value], index: usize) -> Result<&str, RpcError> {
    args.get(index)
        .and_then(Value::as_str)
        .ok_or_else(|| invalid(format!("Argument {} must be text", index + 1)))
}

fn write_text(path: &Path, text: &str) -> std::io::Result<()> {
    let folder = path.parent().filter(|p| !p.as_os_str().is_empty()).unwrap_or(Path::new("."));
    let mut file = tempfile::NamedTempFile::new_in(folder)?;
    file.write_all(text.as_bytes())?;
    file.persist(path)?;
    Ok(())
}

fn is_date(text: &str) -> bool {
    text.len() == 10
        && text.bytes().enumerate().all(|(i, b)| if i == 4 || i == 7 { b == b'-' } else { b.is_ascii_digit() })
}

fn cutoff_error(error: std::io::Error) -> RpcError {
    RpcError::new("CreationsCutoffError", format!("Released-since date file: {error}"))
}

impl CreationsTarget {
    pub(crate) fn new(template_dir: PathBuf) -> Self {
        Self::with_transport(template_dir, Arc::new(ReqwestListingTransport))
    }

    fn with_transport(template_dir: PathBuf, transport: Arc<dyn ListingTransport>) -> Self {
        Self {
            client: ListingClient::new(transport),
            template_dir,
            dialogs: no_dialogs(),
        }
    }

    pub(crate) fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    fn template_path(&self, kind: &DraftKind) -> PathBuf {
        self.template_dir.join(format!("{}.template", kind.id))
    }

    fn template(&self, kind: &DraftKind) -> Result<(String, bool), RpcError> {
        match std::fs::read_to_string(self.template_path(kind)) {
            Ok(text) => Ok((text, true)),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok((kind.default_template(), false)),
            Err(e) => Err(template_error(e)),
        }
    }

    fn template_entry(&self, kind: &DraftKind) -> Result<Value, RpcError> {
        let (text, customized) = self.template(kind)?;
        Ok(json!({ "kind": kind.id, "label": kind.label, "text": text, "customized": customized }))
    }

    fn get_templates(&self) -> Result<Value, RpcError> {
        let templates = drafts::KINDS
            .iter()
            .map(|kind| self.template_entry(kind))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(json!({ "placeholders": drafts::PLACEHOLDERS, "templates": templates }))
    }

    fn set_template(&self, args: &[Value]) -> Result<Value, RpcError> {
        let kind = drafts::kind(string_arg(args, 0))?;
        let text = text_arg(args, 1)?.replace("\r\n", "\n");
        if text.len() > MAX_TEMPLATE_BYTES {
            return Err(invalid(format!("A template is at most {MAX_TEMPLATE_BYTES} bytes")));
        }
        if text.trim().is_empty() || text == kind.default_template() {
            match std::fs::remove_file(self.template_path(kind)) {
                Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(template_error(e)),
                _ => {}
            }
        } else {
            std::fs::create_dir_all(&self.template_dir).map_err(template_error)?;
            write_text(&self.template_path(kind), &text).map_err(template_error)?;
        }
        self.template_entry(kind)
    }

    fn render_drafts(&self, args: &[Value]) -> Result<Value, RpcError> {
        let kind = drafts::kind(string_arg(args, 0))?;
        let template = match string_arg(args, 1) {
            text if text.trim().is_empty() => self.template(kind)?.0,
            text => text.to_string(),
        };
        let items: Vec<Creation> = serde_json::from_value(args.get(2).cloned().unwrap_or_default())
            .map_err(|e| invalid(format!("Picked Creations are not readable: {e}")))?;
        if items.is_empty() {
            return Err(invalid("Pick at least one Creation"));
        }
        let (text, unknown) = drafts::render(kind, &template, &items);
        Ok(json!({ "text": text, "count": items.len(), "unknown": unknown }))
    }

    fn cutoff(&self) -> Result<Value, RpcError> {
        match std::fs::read_to_string(self.template_dir.join(CUTOFF_FILE)) {
            Ok(text) => Ok(Value::from(Some(text.trim()).filter(|date| is_date(date)).unwrap_or_default())),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(Value::from("")),
            Err(e) => Err(cutoff_error(e)),
        }
    }

    fn set_cutoff(&self, args: &[Value]) -> Result<Value, RpcError> {
        let date = text_arg(args, 0)?.trim();
        let path = self.template_dir.join(CUTOFF_FILE);
        if date.is_empty() {
            match std::fs::remove_file(path) {
                Err(e) if e.kind() != std::io::ErrorKind::NotFound => return Err(cutoff_error(e)),
                _ => {}
            }
        } else if is_date(date) {
            std::fs::create_dir_all(&self.template_dir).map_err(cutoff_error)?;
            write_text(&path, date).map_err(cutoff_error)?;
        } else {
            return Err(invalid("The date is written as YYYY-MM-DD"));
        }
        Ok(Value::from(date))
    }

    fn save_images(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = PathBuf::from(string_arg(args, 0).trim());
        let ids: Vec<String> = serde_json::from_value(args.get(1).cloned().unwrap_or_default())
            .map_err(|e| invalid(format!("Picked ids are not readable: {e}")))?;
        images::save(&self.client, &folder, &ids)
    }

    fn browse_for_save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let kind = drafts::kind(string_arg(args, 0))?;
        let filter = format!("{} draft (*.{ext})|*.{ext}", kind.label, ext = kind.extension);
        dialog_result(self.dialogs.pick_save(Some("Save draft"), Some(&filter), None))
    }

    fn save_draft(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = PathBuf::from(string_arg(args, 0).trim());
        let text = text_arg(args, 1)?;
        let is_draft = path
            .extension()
            .and_then(|ext| ext.to_str())
            .is_some_and(|ext| DRAFT_EXTENSIONS.iter().any(|d| ext.eq_ignore_ascii_case(d)));
        if !path.is_absolute() || !is_draft {
            return Err(invalid("Save the draft as a .md or .wiki file with a full path"));
        }
        write_text(&path, text)
            .map_err(|e| RpcError::new("CreationsSaveError", format!("Could not save {}: {e}", path.display())))?;
        Ok(json!({ "path": path.to_string_lossy() }))
    }
}

impl RpcTarget for CreationsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "FetchListing" => self.client.page(args.first().and_then(Value::as_u64).unwrap_or(1).clamp(1, MAX_PAGE)),
            "GetTemplates" => self.get_templates(),
            "SetTemplate" => self.set_template(args),
            "RenderDrafts" => self.render_drafts(args),
            "BrowseForSave" => self.browse_for_save(args),
            "SaveDraft" => self.save_draft(args),
            "GetCutoff" => self.cutoff(),
            "SetCutoff" => self.set_cutoff(args),
            "BrowseForImageFolder" => dialog_result(self.dialogs.pick_folder(Some("Save images to"), None)),
            "SaveImages" => self.save_images(args),
            _ => Err(RpcError::unknown_method("creations", method)),
        }
    }
}
