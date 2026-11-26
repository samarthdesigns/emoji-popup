//! Local state: settings file, API keys in the OS keyring, and emoji usage counts.
use serde::{Deserialize, Serialize};
use std::collections::HashMap;
use std::fs;
use std::path::PathBuf;

const SERVICE: &str = "emoji-popup";

#[derive(Serialize, Deserialize, Clone)]
#[serde(default)]
pub struct Config {
    pub provider: String,          // "" until the person picks one
    pub model: Option<String>,     // auto-picked model, cached
    pub model_checked: u64,        // unix secs of last pick
    pub ollama_url: String,
    pub theme: String,             // system | light | dark
    pub local_only: bool,          // "Truly local": never call an AI
    pub popup_delay_ms: u32,       // extra wait before reading the text box (0–5000)
    pub onboarded: bool,           // first-run setup finished
    pub shortcut_ai: String,       // portable key text, e.g. "F7" or "Meta+Shift+J"; "" = platform default
    pub shortcut_local: String,
    pub autostart: bool,           // start when the person logs in
}
impl Default for Config {
    fn default() -> Self {
        Config { provider: String::new(), model: None, model_checked: 0,
                 ollama_url: "http://localhost:11434".into(), theme: "system".into(), local_only: false, popup_delay_ms: 0,
                 onboarded: false, shortcut_ai: String::new(), shortcut_local: String::new(), autostart: true }
    }
}

fn config_dir() -> PathBuf { dirs::config_dir().unwrap_or_default().join("emoji-popup") }
fn data_dir() -> PathBuf { dirs::data_dir().unwrap_or_default().join("emoji-popup") }

pub fn config() -> Config {
    fs::read_to_string(config_dir().join("config.json")).ok()
        .and_then(|s| serde_json::from_str(&s).ok()).unwrap_or_default()
}
pub fn save_config(c: &Config) {
    let _ = fs::create_dir_all(config_dir());
    let _ = fs::write(config_dir().join("config.json"), serde_json::to_string_pretty(c).unwrap());
}

pub fn key_get(provider: &str) -> Option<String> {
    keyring::Entry::new(SERVICE, provider).ok()?.get_password().ok().filter(|k| !k.is_empty())
}
pub fn key_set(provider: &str, key: &str) -> Result<(), String> {
    keyring::Entry::new(SERVICE, provider).and_then(|e| e.set_password(key))
        .map_err(|e| format!("Couldn't save the key to the system keyring: {e}"))
}
pub fn key_delete(provider: &str) {
    if let Ok(e) = keyring::Entry::new(SERVICE, provider) { let _ = e.delete_credential(); }
}

fn history_path() -> PathBuf { data_dir().join("history.json") }
fn history() -> HashMap<String, u64> {
    fs::read_to_string(history_path()).ok().and_then(|s| serde_json::from_str(&s).ok()).unwrap_or_default()
}
pub fn record(emoji: &str) {
    if emoji.is_empty() { return; }
    let mut h = history();
    *h.entry(emoji.to_string()).or_default() += 1;
    let _ = fs::create_dir_all(data_dir());
    let _ = fs::write(history_path(), serde_json::to_string(&h).unwrap());
}
/// AI picks first, then the most-used / default emojis, 3 total, no repeats.
pub fn fill(mut picks: Vec<String>) -> Vec<String> {
    for e in top_n(6) { if picks.len() >= 3 { break; } if !picks.contains(&e) { picks.push(e); } }
    picks.truncate(3);
    picks
}
pub fn top3() -> Vec<String> { top_n(3) }
fn top_n(n: usize) -> Vec<String> {
    let mut v: Vec<(String, u64)> = history().into_iter().collect();
    v.sort_by(|a, b| b.1.cmp(&a.1).then(a.0.cmp(&b.0)));
    let mut out: Vec<String> = v.into_iter().map(|(e, _)| e).take(n).collect();
    for d in ["❤️", "😂", "👍"] {
        if out.len() >= n { break; }
        if !out.iter().any(|e| e == d) { out.push(d.into()); }
    }
    out
}

#[cfg(test)]
mod tests {
    #[test]
    #[ignore] // touches the real system keyring
    fn keyring_roundtrip() {
        let e = keyring::Entry::new("emoji-popup-selftest", "probe").unwrap();
        e.set_password("not-a-real-key").unwrap();
        assert_eq!(e.get_password().unwrap(), "not-a-real-key");
        e.delete_credential().unwrap();
        assert!(e.get_password().is_err());
    }
}
