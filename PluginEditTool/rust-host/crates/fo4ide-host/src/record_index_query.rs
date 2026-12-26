use std::collections::HashMap;
use std::path::{Path, PathBuf};

use radicle_ffi::records::RecordSearchQuery;
use rusqlite::{params, types::Value as SqlValue, Connection};

use super::{
    normalize_path_key, IndexedRecord, IndexedSearchHit, IndexedSearchResult, RecordIndexError,
};

pub(crate) fn query_signature_counts(
    conn: &Connection,
    plugin_path: &Path,
) -> Result<Vec<(String, usize)>, RecordIndexError> {
    let path_key = normalize_path_key(plugin_path);
    let mut stmt = conn.prepare(
        "SELECT r.signature, COUNT(*)
         FROM records r
         JOIN plugins p ON p.id = r.plugin_id
         WHERE p.path_key = ?1 AND r.signature != 'TES4'
         GROUP BY r.signature
         ORDER BY r.signature ASC",
    )?;
    let rows = stmt
        .query_map(params![path_key], |row| {
            let sig: String = row.get(0)?;
            let count: i64 = row.get(1)?;
            Ok((sig, count.max(0) as usize))
        })?
        .collect::<Result<Vec<_>, _>>()?;
    Ok(rows)
}

pub(crate) fn query_plugin_records(
    conn: &Connection,
    plugin_path: &Path,
    signature: Option<&str>,
    offset: usize,
    limit: Option<usize>,
) -> Result<(usize, Vec<IndexedRecord>), RecordIndexError> {
    let path_key = normalize_path_key(plugin_path);
    let sig_filter = signature.map(str::trim).filter(|s| !s.is_empty());

    let total: i64 = match sig_filter {
        Some(sig) => conn.query_row(
            "SELECT COUNT(*) FROM records r
             JOIN plugins p ON p.id = r.plugin_id
             WHERE p.path_key = ?1 AND r.signature != 'TES4' AND r.signature = ?2",
            params![path_key, sig],
            |row| row.get(0),
        )?,
        None => conn.query_row(
            "SELECT COUNT(*) FROM records r
             JOIN plugins p ON p.id = r.plugin_id
             WHERE p.path_key = ?1 AND r.signature != 'TES4'",
            params![path_key],
            |row| row.get(0),
        )?,
    };

    let limit_val = limit.filter(|&l| l > 0).map_or(-1i64, |l| l as i64);
    let offset_val = offset as i64;
    let sql = if sig_filter.is_some() {
        "SELECT r.form_key, r.owner_plugin, r.local_id, r.signature, r.editor_id, r.name_text, r.record_flags, r.deleted
         FROM records r
         JOIN plugins p ON p.id = r.plugin_id
         WHERE p.path_key = ?1 AND r.signature != 'TES4' AND r.signature = ?2
         ORDER BY r.id ASC
         LIMIT ?3 OFFSET ?4"
    } else {
        "SELECT r.form_key, r.owner_plugin, r.local_id, r.signature, r.editor_id, r.name_text, r.record_flags, r.deleted
         FROM records r
         JOIN plugins p ON p.id = r.plugin_id
         WHERE p.path_key = ?1 AND r.signature != 'TES4'
         ORDER BY r.id ASC
         LIMIT ?2 OFFSET ?3"
    };

    let mut stmt = conn.prepare(sql)?;
    let rows = match sig_filter {
        Some(sig) => stmt
            .query_map(params![path_key, sig, limit_val, offset_val], map_indexed_record)?
            .collect::<Result<Vec<_>, _>>()?,
        None => stmt
            .query_map(params![path_key, limit_val, offset_val], map_indexed_record)?
            .collect::<Result<Vec<_>, _>>()?,
    };
    Ok((total.max(0) as usize, rows))
}

pub(crate) fn query_search(
    conn: &Connection,
    plugins: &[(usize, PathBuf, String)],
    query: &RecordSearchQuery,
) -> Result<IndexedSearchResult, RecordIndexError> {
    if plugins.is_empty() {
        return Ok(IndexedSearchResult {
            hits: Vec::new(),
            truncated: false,
        });
    }

    let mut plugin_meta: HashMap<String, (usize, String)> = HashMap::new();
    let mut plugin_keys: Vec<(usize, String)> = Vec::with_capacity(plugins.len());
    for (idx, path, filename) in plugins {
        let key = normalize_path_key(path);
        plugin_meta.insert(key.clone(), (*idx, filename.clone()));
        plugin_keys.push((*idx, key));
    }

    let (sql, bound_values) = build_search_sql(&plugin_keys, query);
    let mut stmt = conn.prepare(&sql)?;
    let mut rows = stmt.query(rusqlite::params_from_iter(bound_values.iter()))?;

    let limit = normalize_search_limit(query.limit);
    let mut hits = Vec::new();
    let mut truncated = false;
    while let Some(row) = rows.next()? {
        if hits.len() >= limit {
            truncated = true;
            break;
        }
        let path_key: String = row.get(0)?;
        let form_key: String = row.get(1)?;
        let signature: String = row.get(2)?;
        let editor_id: String = row.get(3)?;
        let name_raw: String = row.get(4)?;
        let (plugin_index, plugin) = plugin_meta
            .get(&path_key)
            .cloned()
            .unwrap_or_else(|| (0, String::new()));
        hits.push(IndexedSearchHit {
            form_key,
            signature,
            plugin_index,
            plugin,
            editor_id,
            name_text: (!name_raw.is_empty()).then_some(name_raw),
        });
    }

    Ok(IndexedSearchResult { hits, truncated })
}

fn map_indexed_record(row: &rusqlite::Row<'_>) -> rusqlite::Result<IndexedRecord> {
    let editor_raw: String = row.get(4)?;
    let name_raw: String = row.get(5)?;
    let deleted_int: i64 = row.get(7)?;
    Ok(IndexedRecord {
        form_key: row.get(0)?,
        owner_plugin: row.get(1)?,
        local_id: row.get::<_, i64>(2)? as u32,
        signature: row.get(3)?,
        editor_id: (!editor_raw.is_empty()).then_some(editor_raw),
        name_text: (!name_raw.is_empty()).then_some(name_raw),
        record_flags: row.get::<_, i64>(6)? as u32,
        deleted: deleted_int != 0,
    })
}

fn partition_text_tokens(raw: &str) -> (Option<String>, Vec<String>) {
    let mut fts_tokens = Vec::new();
    let mut short_tokens = Vec::new();
    for tok in raw.split_whitespace().map(str::trim).filter(|t| !t.is_empty()) {
        if tok.chars().count() >= 3 {
            let escaped = tok.replace('"', "\"\"");
            fts_tokens.push(format!("\"{escaped}\""));
        } else {
            short_tokens.push(tok.to_ascii_lowercase());
        }
    }
    let fts_query = (!fts_tokens.is_empty()).then(|| fts_tokens.join(" "));
    (fts_query, short_tokens)
}

enum FormIdFilter {
    FormKey { local_id: u32, owner_plugin: String },
    LoadOrderFormId { plugin_index: usize, local_id: u32 },
    LocalFormId(u32),
    ExactFormKey(String),
}

fn parse_form_id_filter(raw: &str) -> FormIdFilter {
    if let Some((id_part, plugin_part)) = raw.split_once(':') {
        let id_clean = id_part
            .trim()
            .strip_prefix("0x")
            .or_else(|| id_part.trim().strip_prefix("0X"))
            .unwrap_or(id_part.trim());
        let plugin_clean = plugin_part.trim();
        if !plugin_clean.is_empty() {
            if let Ok(val) = u32::from_str_radix(id_clean, 16) {
                return FormIdFilter::FormKey {
                    local_id: val & 0x00FF_FFFF,
                    owner_plugin: plugin_clean.to_ascii_lowercase(),
                };
            }
        }
        return FormIdFilter::ExactFormKey(raw.to_ascii_uppercase());
    }

    let stripped = raw
        .strip_prefix("0x")
        .or_else(|| raw.strip_prefix("0X"))
        .unwrap_or(raw);
    if !stripped.is_empty() && stripped.len() <= 8 {
        if let Ok(val) = u32::from_str_radix(stripped, 16) {
            if stripped.len() > 6 {
                return FormIdFilter::LoadOrderFormId {
                    plugin_index: (val >> 24) as usize,
                    local_id: val & 0x00FF_FFFF,
                };
            }
            return FormIdFilter::LocalFormId(val);
        }
    }
    FormIdFilter::ExactFormKey(raw.to_ascii_uppercase())
}

fn glob_to_like(pattern: &str) -> String {
    let mut out = String::with_capacity(pattern.len() + 2);
    for ch in pattern.chars() {
        match ch {
            '*' => out.push('%'),
            '?' => out.push('_'),
            '%' | '_' | '\\' => {
                out.push('\\');
                out.push(ch);
            }
            other => out.push(other),
        }
    }
    out
}

fn escape_like_literal(literal: &str) -> String {
    let mut out = String::with_capacity(literal.len() + 2);
    for ch in literal.chars() {
        match ch {
            '%' | '_' | '\\' => {
                out.push('\\');
                out.push(ch);
            }
            other => out.push(other),
        }
    }
    out
}

fn normalize_search_limit(raw: usize) -> usize {
    if raw == 0 { 200 } else { raw }
}

fn append_text_filters(
    fts_match: Option<String>,
    short_tokens: Vec<String>,
    conditions: &mut Vec<String>,
    values: &mut Vec<SqlValue>,
) {
    if let Some(fts) = fts_match {
        conditions.push("records_fts MATCH ?".to_string());
        values.push(SqlValue::Text(fts));
    }
    for tok in short_tokens {
        let pattern = format!("%{}%", escape_like_literal(&tok));
        conditions.push(
            "(LOWER(r.form_key) LIKE ? ESCAPE '\\' OR LOWER(r.signature) LIKE ? ESCAPE '\\' OR LOWER(r.editor_id) LIKE ? ESCAPE '\\' OR LOWER(r.name_text) LIKE ? ESCAPE '\\')"
                .to_string(),
        );
        for _ in 0..4 {
            values.push(SqlValue::Text(pattern.clone()));
        }
    }
}

fn append_form_id_filter(
    form_id: &str,
    plugin_keys: &[(usize, String)],
    conditions: &mut Vec<String>,
    values: &mut Vec<SqlValue>,
) {
    match parse_form_id_filter(form_id) {
        FormIdFilter::FormKey {
            local_id,
            owner_plugin,
        } => {
            conditions.push("r.local_id = ? AND LOWER(r.owner_plugin) = ?".to_string());
            values.push(SqlValue::Integer(local_id as i64));
            values.push(SqlValue::Text(owner_plugin));
        }
        FormIdFilter::LoadOrderFormId {
            plugin_index,
            local_id,
        } => {
            let matching_keys: Vec<&String> = plugin_keys
                .iter()
                .filter(|(idx, _)| *idx == plugin_index)
                .map(|(_, key)| key)
                .collect();
            if matching_keys.is_empty() {
                conditions.push("0 = 1".to_string());
            } else {
                let ph: Vec<&str> = matching_keys.iter().map(|_| "?").collect();
                conditions.push(format!(
                    "r.local_id = ? AND p.path_key IN ({})",
                    ph.join(", ")
                ));
                values.push(SqlValue::Integer(local_id as i64));
                for key in matching_keys {
                    values.push(SqlValue::Text(key.clone()));
                }
            }
        }
        FormIdFilter::LocalFormId(local_id) => {
            conditions.push("r.local_id = ?".to_string());
            values.push(SqlValue::Integer(local_id as i64));
        }
        FormIdFilter::ExactFormKey(exact) => {
            conditions.push("UPPER(r.form_key) = ?".to_string());
            values.push(SqlValue::Text(exact));
        }
    }
}

fn append_metadata_filters(
    query: &RecordSearchQuery,
    conditions: &mut Vec<String>,
    values: &mut Vec<SqlValue>,
) {
    if !query.signatures.is_empty() {
        let sig_ph: Vec<&str> = query.signatures.iter().map(|_| "?").collect();
        conditions.push(format!("UPPER(r.signature) IN ({})", sig_ph.join(", ")));
        for sig in &query.signatures {
            values.push(SqlValue::Text(sig.to_ascii_uppercase()));
        }
    }
    if let Some(editor_id) = query.editor_id.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        conditions.push("LOWER(r.editor_id) LIKE ? ESCAPE '\\'".to_string());
        values.push(SqlValue::Text(format!(
            "%{}%",
            escape_like_literal(&editor_id.to_ascii_lowercase())
        )));
    }
    if let Some(pattern) = query
        .editor_id_pattern
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
    {
        conditions.push("LOWER(r.editor_id) LIKE ? ESCAPE '\\'".to_string());
        values.push(SqlValue::Text(glob_to_like(&pattern.to_ascii_lowercase())));
    }
    if let Some(name) = query
        .display_name
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
    {
        conditions.push("LOWER(r.name_text) LIKE ? ESCAPE '\\'".to_string());
        values.push(SqlValue::Text(format!(
            "%{}%",
            escape_like_literal(&name.to_ascii_lowercase())
        )));
    }
}

fn build_search_sql(
    plugin_keys: &[(usize, String)],
    query: &RecordSearchQuery,
) -> (String, Vec<SqlValue>) {
    let mut values: Vec<SqlValue> = Vec::new();
    let (fts_match, short_tokens) = query
        .text
        .as_deref()
        .map(partition_text_tokens)
        .unwrap_or((None, Vec::new()));

    let order_tuples: Vec<&str> = plugin_keys.iter().map(|_| "(?, ?)").collect();
    for (idx, key) in plugin_keys {
        values.push(SqlValue::Text(key.clone()));
        values.push(SqlValue::Integer(*idx as i64));
    }

    let mut sql = format!(
        "WITH load_order(path_key, ord) AS (VALUES {})
         SELECT p.path_key, r.form_key, r.signature, r.editor_id, r.name_text
         FROM records r
         JOIN plugins p ON p.id = r.plugin_id
         JOIN load_order lo ON lo.path_key = p.path_key",
        order_tuples.join(", ")
    );
    if fts_match.is_some() {
        sql.push_str(" JOIN records_fts ON records_fts.rowid = r.id");
    }

    let mut conditions = vec!["r.signature != 'TES4'".to_string()];
    append_text_filters(fts_match, short_tokens, &mut conditions, &mut values);
    append_metadata_filters(query, &mut conditions, &mut values);
    if let Some(form_id) = query.form_id.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        append_form_id_filter(form_id, plugin_keys, &mut conditions, &mut values);
    }

    sql.push_str(" WHERE ");
    sql.push_str(&conditions.join(" AND "));
    sql.push_str(" ORDER BY lo.ord ASC, r.id ASC LIMIT ?");
    let limit = normalize_search_limit(query.limit);
    let sql_limit = limit.saturating_add(1).min(i64::MAX as usize) as i64;
    values.push(SqlValue::Integer(sql_limit));

    (sql, values)
}
