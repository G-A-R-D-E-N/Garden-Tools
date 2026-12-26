use std::path::Path;

use radicle_ffi::swf::{SwfMovie, SwfPlanResult};
use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::json;

use super::save::file_stamp;
use super::Step;
use super::{Document, Out, SwfError, SwfTarget};

pub(super) fn snapshot(doc: &Document, changed: bool) -> Out {
    let current = doc.history.write_bytes()?;
    let mut body = json!({
        "changed": changed,
        "revision": doc.history.revision()?,
        "undo": doc.history.undo_count()?,
        "redo": doc.history.redo_count()?,
        "dirty": current != doc.saved,
        "archived": doc.archived,
        "path": doc.path,
    });
    match doc.movie.info() {
        Ok(info) => {
            body["frameCount"] = json!(info.frame_count);
            body["frameRate"] = json!(info.frame_rate);
            body["tagCount"] = json!(info.tag_count);
            body["abcCount"] = json!(info.abc_count);
        }
        Err(err) => body["infoError"] = json!(err.to_string()),
    }
    Ok(body)
}

impl SwfTarget {
    pub(super) fn adopt(
        &self,
        slot: &mut Option<Document>,
        movie: SwfMovie,
        label: String,
        archived: bool,
    ) -> Out {
        let history = movie.create_history()?;
        let saved = history.write_bytes()?;
        let disk = (!archived)
            .then(|| file_stamp(Path::new(&label)))
            .flatten();
        let doc = Document {
            history,
            movie,
            path: Some(label),
            archived,
            saved,
            disk,
        };
        let body = snapshot(&doc, false)?;
        *slot = Some(doc);
        Ok(body)
    }

    fn reopen(&self, lib: &RadicleLibrary, doc: &mut Document) -> Result<(), SwfError> {
        let bytes = doc.history.write_bytes()?;
        doc.movie = lib.swf_open_bytes(&bytes)?;
        Ok(())
    }

    pub(super) fn refresh(
        &self,
        lib: &RadicleLibrary,
        doc: &mut Document,
        step: Step,
        changed: bool,
    ) -> Result<(), SwfError> {
        let Err(err) = self.reopen(lib, doc) else {
            return Ok(());
        };
        let rolled_back = match step {
            Step::Edit if !changed => None,
            Step::Edit | Step::Redo => Some(doc.history.undo()),
            Step::Undo => Some(doc.history.redo()),
        };
        if matches!(rolled_back, Some(Ok(_))) {
            let _ = self.reopen(lib, doc);
        }
        Err(err)
    }

    pub(super) fn edited(
        &self,
        lib: &RadicleLibrary,
        doc: &mut Document,
        result: Result<SwfPlanResult, RadicleError>,
    ) -> Out {
        let result = result?;
        self.refresh(lib, doc, Step::Edit, result.changed)?;
        snapshot(doc, result.changed)
    }
}
