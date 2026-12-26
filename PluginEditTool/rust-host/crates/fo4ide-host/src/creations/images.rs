use std::io::Write;
use std::path::Path;

use serde_json::{json, Value};

use super::client::{Gallery, ListingClient, MAX_IMAGE_BYTES};
use crate::rpc::RpcError;

const MAX_REQUESTS: usize = 100;
const MAX_TITLE_CHARS: usize = 60;
const MAX_ID_CHARS: usize = 40;
const EXTENSIONS: [(&str, &str); 4] =
    [("image/png", "png"), ("image/jpeg", "jpg"), ("image/webp", "webp"), ("image/gif", "gif")];

fn invalid(message: &str) -> RpcError {
    RpcError::new("InvalidArgument", message)
}

fn safe_part(text: &str, limit: usize) -> String {
    let safe: String = text
        .chars()
        .map(|c| if c.is_alphanumeric() || c == '-' || c == '_' { c } else { '_' })
        .collect();
    safe.trim_matches('_').chars().take(limit).collect()
}

fn file_stem(title: &str, id: &str, number: usize) -> String {
    let title = safe_part(title, MAX_TITLE_CHARS);
    let title = if title.is_empty() { "creation" } else { title.as_str() };
    format!("{title}_{}_{number:02}", safe_part(id, MAX_ID_CHARS))
}

fn extension(content_type: &str) -> Option<&'static str> {
    let kind = content_type.split(';').next().unwrap_or_default().trim();
    EXTENSIONS
        .iter()
        .find(|(name, _)| kind.eq_ignore_ascii_case(name))
        .map(|(_, extension)| *extension)
}

fn write_new(folder: &Path, name: &str, bytes: &[u8]) -> std::io::Result<()> {
    let mut file = tempfile::NamedTempFile::new_in(folder)?;
    file.write_all(bytes)?;
    file.persist_noclobber(folder.join(name))?;
    Ok(())
}

fn fetch_into(client: &ListingClient, folder: &Path, stem: &str, url: &str) -> Result<(), RpcError> {
    let image = client.image(url)?;
    let refused = |why: String| RpcError::new("CreationsImageRefused", why);
    let extension = extension(&image.content_type)
        .ok_or_else(|| refused(format!("the reply is not a supported image ({})", image.content_type)))?;
    if image.bytes.len() > MAX_IMAGE_BYTES {
        return Err(refused(format!("the image is over the {MAX_IMAGE_BYTES}-byte cap")));
    }
    write_new(folder, &format!("{stem}.{extension}"), &image.bytes)
        .map_err(|e| RpcError::new("CreationsSaveError", format!("could not write the file: {e}")))
}

pub(crate) fn save(client: &ListingClient, folder: &Path, ids: &[String]) -> Result<Value, RpcError> {
    if !folder.is_absolute() || !folder.is_dir() {
        return Err(invalid("Choose an existing folder for the images"));
    }
    if ids.is_empty() {
        return Err(invalid("Pick at least one Creation"));
    }
    let galleries = ids
        .iter()
        .map(|id| {
            client
                .gallery(id)
                .map(|gallery| (id, gallery))
                .ok_or_else(|| invalid("Fetch the listing again before saving these images"))
        })
        .collect::<Result<Vec<(&String, Gallery)>, _>>()?;

    let (mut saved, mut skipped, mut requests) = (0, 0, 0);
    let mut failed = Vec::new();
    'mods: for (id, gallery) in &galleries {
        if gallery.urls.is_empty() {
            failed.push(format!("{}: no images are listed.", gallery.title));
        }
        for (index, url) in gallery.urls.iter().enumerate() {
            let stem = file_stem(&gallery.title, id, index + 1);
            if EXTENSIONS.iter().any(|(_, extension)| folder.join(format!("{stem}.{extension}")).exists()) {
                skipped += 1;
                continue;
            }
            if requests == MAX_REQUESTS {
                failed.push(format!("Stopped after {MAX_REQUESTS} images; press again for the rest."));
                break 'mods;
            }
            requests += 1;
            match fetch_into(client, folder, &stem, url) {
                Ok(()) => saved += 1,
                Err(error) => {
                    failed.push(format!("{} image {}: {}.", gallery.title, index + 1, error.message));
                    if error.kind == "CreationsRateLimited" {
                        break 'mods;
                    }
                }
            }
        }
    }
    Ok(json!({ "folder": folder.to_string_lossy(), "saved": saved, "skipped": skipped, "failed": failed }))
}
