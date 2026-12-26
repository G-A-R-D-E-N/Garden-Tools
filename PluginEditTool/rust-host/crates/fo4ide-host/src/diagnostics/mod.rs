pub mod parser;
pub mod verdict;

use radicle_ffi::archive::Ba2IntegrityFinding;
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum Confidence {
    Low,
    Medium,
    High,
}

impl Confidence {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::High => "high",
            Self::Medium => "medium",
            Self::Low => "low",
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum ReportKind {
    Crash,
    Freeze,
    Unknown,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum CrashReportFormat {
    DumpDiverJson,
    Buffout4Log,
    CrashLoggerLog,
    GenericText,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Suspect {
    pub kind: String,
    pub name: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub form_id: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub editor_id: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub plugin: Option<String>,
    pub confidence: Confidence,
    pub reason: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Verdict {
    pub kind: String,
    pub title: String,
    pub summary: String,
    pub confidence: Confidence,
    pub suspects: Vec<Suspect>,
    pub evidence: Vec<String>,
    pub advice: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Ba2FindingSummary {
    pub code: String,
    pub severity: String,
    pub path: String,
    pub message: String,
}

impl From<&Ba2IntegrityFinding> for Ba2FindingSummary {
    fn from(f: &Ba2IntegrityFinding) -> Self {
        Self {
            code: f.code.clone(),
            severity: f.severity.clone(),
            path: f.path.clone(),
            message: f.message.clone(),
        }
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct RecordReference {
    pub form_id: Option<String>,
    pub editor_id: Option<String>,
    pub plugin: Option<String>,
    pub record_type: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ParsedCrashReport {
    pub format: CrashReportFormat,
    pub report_kind: ReportKind,
    pub exception_code: Option<String>,
    pub faulting_module: Option<String>,
    pub faulting_offset: Option<String>,
    pub probable_callstack: Vec<String>,
    pub call_stack: Vec<String>,
    pub plugins: Vec<String>,
    pub load_order_plugins: Vec<String>,
    pub records: Vec<RecordReference>,
    pub meshes: Vec<String>,
    pub archives: Vec<String>,
    pub truncated_archives: Vec<String>,
    pub missing_masters: Vec<String>,
    pub npc_cycle_clues: Vec<String>,
    pub raw_clues: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct CrashAnalysisResult {
    pub format: CrashReportFormat,
    pub report_kind: ReportKind,
    pub exception_code: Option<String>,
    pub faulting_module: Option<String>,
    pub summary: String,
    pub top_confidence: Confidence,
    pub verdicts: Vec<Verdict>,
    pub suspects: Vec<Suspect>,
    pub evidence: Vec<String>,
    pub resolved_plugins: Vec<String>,
    pub ba2_findings: Vec<Ba2FindingSummary>,
}

/// Analyze a crash or freeze report (Dump Diver JSON or Buffout 4 / Crash Logger text)
/// against optional loaded plugin names, official plugin names, and BA2 integrity findings.
pub fn analyze_crash_report_text(
    content: &str,
    loaded_plugins: &[String],
    official_plugins: Option<&[String]>,
    ba2_findings: &[Ba2FindingSummary],
) -> CrashAnalysisResult {
    let parsed = parser::parse_report(content);
    verdict::build_analysis(parsed, loaded_plugins, official_plugins, ba2_findings)
}
