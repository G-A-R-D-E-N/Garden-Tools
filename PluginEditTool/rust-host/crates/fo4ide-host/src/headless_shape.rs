//! Row filtering and formatting for headless reports.

use serde_json::{json, Map, Value};

use crate::headless::Outcome;

#[derive(Debug, Clone, Copy, PartialEq, Eq, clap::ValueEnum)]
pub enum OutputFormat {
    Text,
    Json,
    Jsonl,
}

#[derive(Debug, Clone, Default, clap::Args)]
pub struct OutputShape {
    /// Output format; jsonl prints one report row per line.
    #[arg(long, value_enum)]
    pub format: Option<OutputFormat>,
    /// Keep only these row fields (comma separated, dotted for nested).
    #[arg(long, value_name = "FIELDS", value_delimiter = ',')]
    pub fields: Vec<String>,
    /// Keep rows matching field=value, field!=value or field~text; repeat to require all.
    #[arg(long = "where", value_name = "FILTER")]
    pub filters: Vec<String>,
    /// Count rows per value of one field.
    #[arg(long, value_name = "FIELD")]
    pub group_by: Option<String>,
    /// Print only the number of matching rows.
    #[arg(long)]
    pub count_only: bool,
}

#[derive(Debug, PartialEq, Eq)]
enum Operator {
    Equal,
    NotEqual,
    Contains,
}

#[derive(Debug)]
struct Filter {
    field: String,
    operator: Operator,
    value: String,
}

/// The body key holding a switch's report rows, for the switches that have them.
pub(crate) fn row_key(mode: &str) -> Option<&'static str> {
    match mode {
        "check" => Some("findings"),
        "generate-previs" => Some("cells"),
        "hazards" | "explain" | "quest-status" | "capabilities" | "help-search" => Some("rows"),
        _ => None,
    }
}

impl OutputShape {
    pub(crate) fn reshapes(&self) -> bool {
        !self.fields.is_empty() || !self.filters.is_empty() || self.group_by.is_some() || self.count_only
    }

    pub(crate) fn format_for(&self, json_switch: bool) -> OutputFormat {
        self.format.unwrap_or(if json_switch { OutputFormat::Json } else { OutputFormat::Text })
    }

    // Constraint: runs before the switch does, so a refused request writes nothing.
    pub(crate) fn validate(&self, mode: &str, json_switch: bool) -> Result<(), String> {
        if json_switch && self.format.is_some_and(|format| format != OutputFormat::Json) {
            return Err("ConflictingSwitches: --json contradicts --format".to_string());
        }
        if self.reshapes() && mode == "generate-previs" {
            return Err(
                "UnsupportedSwitch: --generate-previs writes files before producing rows and does not take --fields, --where, --group-by or --count-only"
                    .to_string(),
            );
        }
        if (self.reshapes() || self.format == Some(OutputFormat::Jsonl)) && row_key(mode).is_none() {
            return Err(format!(
                "UnsupportedSwitch: --{mode} has no report rows for --fields, --where, --group-by, --count-only or jsonl"
            ));
        }
        if self.count_only && (self.group_by.is_some() || !self.fields.is_empty()) {
            return Err("ConflictingSwitches: --count-only takes neither --group-by nor --fields".to_string());
        }
        if self.group_by.is_some() && !self.fields.is_empty() {
            return Err("ConflictingSwitches: --group-by takes no --fields".to_string());
        }
        self.filters.iter().try_for_each(|raw| parse_filter(raw).map(drop))
    }
}

fn parse_filter(raw: &str) -> Result<Filter, String> {
    let invalid = || format!("InvalidFilter: {raw} is not field=value, field!=value or field~text");
    let at = raw.find(['=', '~']).ok_or_else(invalid)?;
    let (mut field, value) = (&raw[..at], &raw[at + 1..]);
    let operator = if raw[at..].starts_with('~') {
        Operator::Contains
    } else if let Some(name) = field.strip_suffix('!') {
        field = name;
        Operator::NotEqual
    } else {
        Operator::Equal
    };
    if field.is_empty() {
        return Err(invalid());
    }
    Ok(Filter { field: field.to_string(), operator, value: value.to_string() })
}

fn lookup<'a>(row: &'a Value, path: &str) -> Option<&'a Value> {
    path.split('.').try_fold(row, |value, part| match value {
        Value::Array(items) => part.parse::<usize>().ok().and_then(|index| items.get(index)),
        other => other.get(part),
    })
}

fn value_text(value: &Value) -> String {
    value.as_str().map_or_else(|| value.to_string(), str::to_string)
}

// An array field matches when any of its elements does.
fn matches(row: &Value, filter: &Filter) -> bool {
    let wanted = filter.value.to_lowercase();
    let test = |value: &Value| {
        let text = value_text(value).to_lowercase();
        if filter.operator == Operator::Contains {
            text.contains(&wanted)
        } else {
            text == wanted
        }
    };
    let found = lookup(row, &filter.field).is_some_and(|value| match value {
        Value::Array(items) => items.iter().any(test),
        other => test(other),
    });
    found != (filter.operator == Operator::NotEqual)
}

fn known_field(rows: &[Value], field: &str) -> Result<(), String> {
    if rows.is_empty() || rows.iter().any(|row| lookup(row, field).is_some()) {
        Ok(())
    } else {
        Err(format!("UnknownField: no row has the field {field}"))
    }
}

fn group(rows: &[Value], field: &str) -> Vec<Value> {
    let mut groups: Vec<(String, Value, u64)> = Vec::new();
    for row in rows {
        let value = lookup(row, field).cloned().unwrap_or(Value::Null);
        let key = value_text(&value);
        match groups.iter_mut().find(|entry| entry.0 == key) {
            Some(entry) => entry.2 += 1,
            None => groups.push((key, value, 1)),
        }
    }
    groups.sort_by(|left, right| right.2.cmp(&left.2).then_with(|| left.0.cmp(&right.0)));
    groups
        .into_iter()
        .map(|(_, value, count)| {
            let mut entry = Map::new();
            entry.insert(field.to_string(), value);
            entry.insert("count".to_string(), json!(count));
            Value::Object(entry)
        })
        .collect()
}

fn line(row: &Value, fields: &[String]) -> String {
    let pair = |name: &str| row.get(name).map(|value| format!("{name}={}", value_text(value)));
    let pairs: Vec<String> = match row.as_object() {
        Some(object) if fields.is_empty() => object.keys().filter_map(|name| pair(name)).collect(),
        _ => fields.iter().filter_map(|name| pair(name)).collect(),
    };
    pairs.join("  ")
}

/// Applies the filters to a report's rows. The exit code still reflects the whole report.
pub(crate) fn apply(shape: &OutputShape, mode: &str, outcome: &mut Outcome) -> Result<(), String> {
    let Some(key) = row_key(mode).filter(|_| shape.reshapes()) else {
        return Ok(());
    };
    let mut rows = match outcome.body[key].take() {
        Value::Array(rows) => rows,
        _ => Vec::new(),
    };
    let filters = shape.filters.iter().map(|raw| parse_filter(raw)).collect::<Result<Vec<_>, _>>()?;
    for filter in &filters {
        known_field(&rows, &filter.field)?;
    }
    rows.retain(|row| filters.iter().all(|filter| matches(row, filter)));
    if shape.count_only {
        outcome.text = rows.len().to_string();
        outcome.body["count"] = json!(rows.len());
        if let Some(body) = outcome.body.as_object_mut() {
            body.remove(key);
        }
        return Ok(());
    }
    if let Some(field) = &shape.group_by {
        known_field(&rows, field)?;
        rows = group(&rows, field);
    } else if !shape.fields.is_empty() {
        for field in &shape.fields {
            known_field(&rows, field)?;
        }
        rows = rows
            .iter()
            .map(|row| {
                Value::Object(
                    shape
                        .fields
                        .iter()
                        .map(|name| (name.clone(), lookup(row, name).cloned().unwrap_or(Value::Null)))
                        .collect(),
                )
            })
            .collect();
    }
    let order: Vec<String> = match &shape.group_by {
        Some(field) => vec![field.clone(), "count".to_string()],
        None => shape.fields.clone(),
    };
    outcome.text = rows.iter().map(|row| line(row, &order)).collect::<Vec<_>>().join("\n");
    outcome.body[key] = Value::Array(rows);
    Ok(())
}
