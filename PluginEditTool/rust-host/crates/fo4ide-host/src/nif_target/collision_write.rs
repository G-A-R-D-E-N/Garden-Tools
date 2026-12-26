use std::path::Path;

use radicle_ffi::nif::NifDoc;
use serde_json::Value;

use super::studio::{exists_as_text, refuse_inputs, saved_reply};
use super::state::NifTarget;
use crate::nif_io::{not_yet_migrated, radicle_error, whole_number};
use crate::rpc::{bool_arg, string_arg, RpcError};

fn donor_choice(owned: &[(usize, u32)], wanted: u32) -> Result<(usize, u32), RpcError> {
    if owned.is_empty() {
        return Err(RpcError::new("InvalidArgument", "donor NIF has no collision body to copy"));
    }
    owned.get(wanted as usize).copied().ok_or_else(|| {
        RpcError::new(
            "InvalidArgument",
            format!("donor_body {wanted} is out of range: the donor has {} collision bodies", owned.len()),
        )
    })
}

// Constraint: a positive mass that rounds to 0 or infinity as f32 is refused, never turned into a static body.
fn mass_kg(value: Option<&Value>) -> Result<f32, RpcError> {
    let kilograms = match value {
        None | Some(Value::Null) => Some(0.0),
        Some(value) => value.as_f64(),
    };
    kilograms
        .filter(|kg| *kg >= 0.0 && (*kg as f32).is_finite() && (*kg == 0.0 || *kg as f32 > 0.0))
        .map(|kg| kg as f32)
        .ok_or_else(|| RpcError::new("InvalidArgument", "massKg must be a mass in kilograms, or 0 for a static body"))
}

impl NifTarget {
    fn collision_saved(&self, action: &str, out: &Path, bytes: &[u8], source: &Path, overwrite: bool) -> Result<Value, RpcError> {
        let (verify, failed) = self.write_and_verify(out, bytes, Some(source), overwrite)?;
        Ok(saved_reply(&format!("collision {action}"), out, &verify, failed))
    }

    fn donor_collision(&self, doc: &NifDoc, args: &[Value]) -> Result<Vec<u8>, RpcError> {
        let wanted = match args.get(7) {
            None | Some(Value::Null) => 0,
            value => whole_number(value, "donorBody", "InvalidArgument")?,
        };
        let (_, _, donor) = self.open(string_arg(args, 4))?;
        let owned: Vec<(usize, u32)> = donor
            .collisions()
            .map_err(|e| radicle_error("NifParseFailed", e))?
            .iter()
            .flat_map(|system| system.owners.iter().map(move |owner| (system.index, owner.body_id)))
            .collect();
        let (system, body_id) = donor_choice(&owned, wanted)?;
        let packfile = donor
            .collision_bytes(system)
            .map_err(|e| radicle_error("NifReadFailed", e))?;
        doc.collision_set(string_arg(args, 1), &packfile, body_id)
            .map_err(|e| radicle_error("NifCollisionFailed", e))
    }

    fn collision_set(&self, args: &[Value]) -> Result<Value, RpcError> {
        let donor_path = match string_arg(args, 3) {
            "donor_nif" => Some(Path::new(string_arg(args, 4).trim())),
            "kind" => None,
            _ => return Err(RpcError::new("InvalidArgument", "source must be donor_nif or kind")),
        };
        if args.get(11).is_some_and(|layer| !layer.is_null()) {
            return Err(not_yet_migrated("Choosing a collision layer in CollisionSet (omit layer)"));
        }
        let mass = match donor_path {
            Some(_) => 0.0,
            None => mass_kg(args.get(6))?,
        };
        let input = Path::new(string_arg(args, 0).trim());
        let output = string_arg(args, 2);
        // Constraint: neither source NIF is ever replaced here, even with overwrite.
        let mut inputs = vec![input];
        inputs.extend(donor_path);
        refuse_inputs(Path::new(output.trim()), &inputs)?;
        let overwrite = bool_arg(args, 8);
        let (out, doc) = self.open_for_write(string_arg(args, 0), output, overwrite)?;
        let bytes = match donor_path {
            Some(_) => self.donor_collision(&doc, args)?,
            None => doc
                .collision_generate(string_arg(args, 1), string_arg(args, 5), mass)
                .map_err(|e| radicle_error("NifCollisionFailed", e))?,
        };
        self.require_unchanged(input, string_arg(args, 9))?;
        if let Some(donor) = donor_path {
            self.require_unchanged(donor, string_arg(args, 10))?;
        }
        self.collision_saved("set", &out, &bytes, input, overwrite)
    }

    fn collision_remove(&self, args: &[Value]) -> Result<Value, RpcError> {
        let input = Path::new(string_arg(args, 0).trim());
        let output = string_arg(args, 2);
        refuse_inputs(Path::new(output.trim()), &[input])?;
        let overwrite = bool_arg(args, 3);
        let (out, doc) = self.open_for_write(string_arg(args, 0), output, overwrite)?;
        let bytes = doc
            .collision_remove(string_arg(args, 1))
            .map_err(|e| radicle_error("NifCollisionFailed", e))?;
        self.require_unchanged(input, string_arg(args, 4))?;
        self.collision_saved("removed", &out, &bytes, input, overwrite)
    }

    pub(super) fn invoke_collision_write(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "CollisionSet" => exists_as_text(self.collision_set(args)),
            "CollisionRemove" => exists_as_text(self.collision_remove(args)),
            _ => return None,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::nif_target::studio::tests::target_in;
    use crate::rpc::RpcTarget;
    use serde_json::json;

    #[test]
    fn donor_body_picks_one_owner_and_rejects_the_rest() {
        let owned = [(0, 3), (1, 7)];
        assert_eq!(donor_choice(&owned, 1).unwrap(), (1, 7));
        assert!(donor_choice(&owned, 2).unwrap_err().message.contains("out of range"));
        assert!(donor_choice(&[], 0).is_err());
    }

    #[test]
    fn mass_is_refused_when_it_cannot_be_stored() {
        assert_eq!(mass_kg(None).unwrap(), 0.0);
        assert_eq!(mass_kg(Some(&json!(2.5))).unwrap(), 2.5);
        for bad in [json!(-1.0), json!(1e-50), json!(1e39), json!("2")] {
            assert!(mass_kg(Some(&bad)).is_err(), "{bad}");
        }
    }

    #[test]
    fn collision_writes_never_replace_a_source_and_refuse_a_layer_choice() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let source = root.path().join("a.nif");
        std::fs::write(&source, b"original").unwrap();
        let path = json!(source.to_string_lossy());
        let removal = [path.clone(), json!("Node"), path.clone(), json!(true)];
        assert_eq!(target.invoke("CollisionRemove", &removal).unwrap_err().kind, "OutputIsInput");
        let generated_over_source = [path.clone(), json!("Node"), path.clone(), json!("kind"), json!(""), json!("box")];
        assert_eq!(target.invoke("CollisionSet", &generated_over_source).unwrap_err().kind, "OutputIsInput");
        let donor_over_source = [path.clone(), json!("Node"), path.clone(), json!("donor_nif"), json!("d.nif")];
        assert_eq!(target.invoke("CollisionSet", &donor_over_source).unwrap_err().kind, "OutputIsInput");
        let mut layered = vec![path.clone(), json!("Node"), json!("b.nif"), json!("kind")];
        layered.resize(11, Value::Null);
        layered.push(json!("L_STATIC"));
        assert_eq!(target.invoke("CollisionSet", &layered).unwrap_err().kind, "NotYetMigrated");
        assert_eq!(std::fs::read(&source).unwrap(), b"original");
    }
}
