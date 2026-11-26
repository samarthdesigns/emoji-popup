//! Provider adapters. Each provider uses its newest model in the cheapest/fastest tier,
//! found from the provider's own model list (no hard-coded version), cached for a week.
use crate::store::{self, Config};
use serde_json::{json, Value};
use std::time::{Duration, SystemTime, UNIX_EPOCH};
use unicode_segmentation::UnicodeSegmentation;

pub const PROVIDERS: [&str; 5] = ["anthropic", "openai", "gemini", "openrouter", "ollama"];
const MAX_CONTEXT_CHARS: usize = 500;

fn agent(timeout_s: u64) -> ureq::Agent {
    ureq::AgentBuilder::new().timeout(Duration::from_secs(timeout_s)).build()
}
fn now() -> u64 { SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0) }

fn err_text(e: ureq::Error) -> String {
    match e {
        ureq::Error::Status(code, r) => {
            let body = r.into_string().unwrap_or_default();
            let msg = serde_json::from_str::<Value>(&body).ok()
                .and_then(|v| v["error"]["message"].as_str().or(v["error"].as_str()).map(String::from))
                .unwrap_or_else(|| body.chars().take(160).collect());
            match code {
                401 | 403 => format!("The key was rejected ({code}). {msg}"),
                429 => format!("Rate limited or out of credit. {msg}"),
                _ => format!("{code}: {msg}"),
            }
        }
        ureq::Error::Transport(t) => format!("Couldn't reach the service: {t}"),
    }
}

pub fn ready() -> bool {
    let c = store::config();
    match c.provider.as_str() {
        "" => false,
        "ollama" => true,
        p => store::key_get(p).is_some(),
    }
}

fn key(c: &Config) -> Result<String, String> {
    if c.provider == "ollama" { return Ok(String::new()); }
    store::key_get(&c.provider).ok_or_else(|| "No API key saved yet. Add one in Emoji Popup settings.".into())
}

// ---------- model picking ----------

fn get_json(url: &str, headers: &[(&str, &str)]) -> Result<Value, String> {
    let mut r = agent(8).get(url);
    for (k, v) in headers { r = r.set(k, v); }
    r.call().map_err(err_text)?.into_json().map_err(|e| e.to_string())
}

fn newest(items: &[Value], id_key: &str, date_key: &str, keep: impl Fn(&str) -> bool) -> Option<String> {
    items.iter()
        .filter_map(|m| Some((m[id_key].as_str()?, m[date_key].clone())))
        .filter(|(id, _)| keep(id))
        .max_by(|a, b| match (&a.1, &b.1) {
            (Value::Number(x), Value::Number(y)) => x.as_f64().partial_cmp(&y.as_f64()).unwrap(),
            (x, y) => x.as_str().unwrap_or("").cmp(y.as_str().unwrap_or("")),
        })
        .map(|(id, _)| id.to_string())
}

fn gemini_version(name: &str) -> f64 {
    name.trim_start_matches("models/").trim_start_matches("gemini-")
        .split('-').next().and_then(|v| v.parse().ok()).unwrap_or(0.0)
}

fn pick_model(c: &Config, key: &str) -> Result<String, String> {
    let skip = |id: &str| ["audio", "realtime", "tts", "transcribe", "search", "image", "live", "embed"]
        .iter().any(|w| id.contains(w));
    let picked = match c.provider.as_str() {
        "anthropic" => {
            let v = get_json("https://api.anthropic.com/v1/models?limit=100",
                             &[("x-api-key", key), ("anthropic-version", "2023-06-01")])?;
            newest(v["data"].as_array().map(|a| a.as_slice()).unwrap_or(&[]), "id", "created_at",
                   |id| id.contains("haiku"))
        }
        "openai" => {
            let v = get_json("https://api.openai.com/v1/models", &[("Authorization", &format!("Bearer {key}"))])?;
            newest(v["data"].as_array().map(|a| a.as_slice()).unwrap_or(&[]), "id", "created",
                   |id| id.contains("nano") && !skip(id))
        }
        "gemini" => {
            let v = get_json("https://generativelanguage.googleapis.com/v1beta/models?pageSize=1000",
                             &[("x-goog-api-key", key)])?;
            let mut names: Vec<String> = v["models"].as_array().into_iter().flatten()
                .filter(|m| m["supportedGenerationMethods"].as_array()
                    .map_or(false, |a| a.iter().any(|x| x == "generateContent")))
                .filter_map(|m| m["name"].as_str().map(String::from))
                .filter(|n| n.contains("flash-lite") && !skip(n)).collect();
            // newest version first; at equal version prefer the stable (shortest) name
            names.sort_by(|a, b| gemini_version(b).partial_cmp(&gemini_version(a)).unwrap()
                .then((a.contains("preview")).cmp(&b.contains("preview")))
                .then(a.len().cmp(&b.len())));
            names.first().map(|n| n.trim_start_matches("models/").to_string())
        }
        "openrouter" => {
            let v = get_json("https://openrouter.ai/api/v1/models", &[])?;
            let all = v["data"].as_array().map(|a| a.as_slice()).unwrap_or(&[]);
            newest(all, "id", "created", |id| id.starts_with("google/") && id.contains("flash-lite") && !skip(id) && !id.ends_with(":free"))
                .or_else(|| newest(all, "id", "created", |id| id.starts_with("anthropic/") && id.contains("haiku")))
        }
        "ollama" => {
            let v = get_json(&format!("{}/api/tags", c.ollama_url.trim_end_matches('/')), &[])?;
            v["models"].as_array().into_iter().flatten()
                .filter(|m| !m["name"].as_str().unwrap_or("").contains("embed"))
                .min_by_key(|m| m["size"].as_u64().unwrap_or(u64::MAX))
                .and_then(|m| m["name"].as_str().map(String::from))
        }
        "" => return Err("Pick an AI service in Emoji Popup settings.".into()),
        p => return Err(format!("Unknown provider {p}")),
    };
    picked.ok_or_else(|| match c.provider.as_str() {
        "ollama" => "Ollama has no models yet. Run: ollama pull gemma3:1b".into(),
        _ => "Couldn't find a small model on this account.".into(),
    })
}

fn model(c: &mut Config, key: &str) -> Result<String, String> {
    if let Some(m) = &c.model {
        if now().saturating_sub(c.model_checked) < 7 * 86400 { return Ok(m.clone()); }
    }
    let m = pick_model(c, key)?;
    c.model = Some(m.clone());
    c.model_checked = now();
    store::save_config(c);
    Ok(m)
}

// ---------- prompting ----------

fn prompt(context: &str, vibe: &str) -> String {
    let tail: String = {
        let chars: Vec<char> = context.chars().collect();
        chars[chars.len().saturating_sub(MAX_CONTEXT_CHARS)..].iter().collect()
    };
    let mut p = String::from(
        "You suggest emojis for someone typing a message. Pick the 3 emojis that best fit \
         the end of their text, most fitting first. Each item must be exactly one emoji. \
         If the text gives no clear emotion or topic, return fewer or an empty list rather than guessing.\n");
    if !tail.trim().is_empty() { p += &format!("Their text:\n<<<\n{tail}\n>>>\n"); }
    if !vibe.trim().is_empty() { p += &format!("The vibe they want: {}\n", vibe.trim()); }
    p += "Reply with only this JSON: {\"emojis\":[\"\",\"\",\"\"]}";
    p
}

fn is_emoji(g: &str) -> bool {
    let c = match g.chars().next() { Some(c) => c, None => return false };
    !c.is_alphanumeric() && !c.is_ascii() && !c.is_whitespace()
        && (c as u32 >= 0x2000 || c == '\u{a9}' || c == '\u{ae}')
}

/// Pull 3 distinct, single emojis out of whatever the model said.
fn parse(text: &str) -> Result<Vec<String>, String> {
    let mut found: Vec<String> = Vec::new();
    let push = |g: &str, found: &mut Vec<String>| {
        let g = g.trim();
        if g.graphemes(true).count() == 1 && is_emoji(g) && !found.iter().any(|x| x == g) {
            found.push(g.to_string());
        }
    };
    if let (Some(a), Some(b)) = (text.find('{'), text.rfind('}')) {
        if let Ok(v) = serde_json::from_str::<Value>(&text[a..=b]) {
            for e in v["emojis"].as_array().into_iter().flatten() {
                if let Some(s) = e.as_str() { push(s, &mut found); }
            }
        }
    }
    if found.len() < 3 {
        for g in text.graphemes(true) { push(g, &mut found); }
    }
    found.truncate(3);
    Ok(found) // 0-3; the caller fills the rest with the person's usual emojis
}

fn call(c: &Config, key: &str, model: &str, p: &str) -> Result<String, String> {
    let a = agent(10);
    let text = match c.provider.as_str() {
        "anthropic" => {
            let v: Value = a.post("https://api.anthropic.com/v1/messages")
                .set("x-api-key", key).set("anthropic-version", "2023-06-01")
                .send_json(json!({"model": model, "max_tokens": 60,
                                  "messages": [{"role": "user", "content": p}]}))
                .map_err(err_text)?.into_json().map_err(|e| e.to_string())?;
            v["content"][0]["text"].as_str().unwrap_or("").to_string()
        }
        "openai" | "openrouter" => {
            let url = if c.provider == "openai" { "https://api.openai.com/v1/chat/completions" }
                      else { "https://openrouter.ai/api/v1/chat/completions" };
            let send = |body: Value| a.post(url).set("Authorization", &format!("Bearer {key}"))
                .set("X-Title", "Emoji Popup").send_json(body);
            let mut body = json!({"model": model, "messages": [{"role": "user", "content": p}],
                                  "max_completion_tokens": 400});
            if c.provider == "openai" { body["reasoning_effort"] = json!("minimal"); }
            let r = match send(body.clone()) {
                // older/newer models may not accept this knob — retry without it
                Err(ureq::Error::Status(400, _)) if c.provider == "openai" => {
                    body.as_object_mut().unwrap().remove("reasoning_effort");
                    send(body)
                }
                r => r,
            };
            let v: Value = r.map_err(err_text)?.into_json().map_err(|e| e.to_string())?;
            v["choices"][0]["message"]["content"].as_str().unwrap_or("").to_string()
        }
        "gemini" => {
            let v: Value = a.post(&format!(
                    "https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent"))
                .set("x-goog-api-key", key)
                .send_json(json!({"contents": [{"parts": [{"text": p}]}],
                                  "generationConfig": {"responseMimeType": "application/json",
                                                       "maxOutputTokens": 400}}))
                .map_err(err_text)?.into_json().map_err(|e| e.to_string())?;
            v["candidates"][0]["content"]["parts"].as_array().into_iter().flatten()
                .filter_map(|x| x["text"].as_str()).collect::<Vec<_>>().join("")
        }
        "ollama" => {
            let v: Value = a.post(&format!("{}/api/chat", c.ollama_url.trim_end_matches('/')))
                .send_json(json!({"model": model, "stream": false, "format": "json",
                                  "messages": [{"role": "user", "content": p}]}))
                .map_err(err_text)?.into_json().map_err(|e| e.to_string())?;
            v["message"]["content"].as_str().unwrap_or("").to_string()
        }
        p => return Err(format!("Unknown provider {p}")),
    };
    Ok(text)
}

/// Returns (3 emojis, model used).
pub fn suggest(context: &str, vibe: &str) -> Result<(Vec<String>, String), String> {
    let mut c = store::config();
    let key = key(&c)?;
    let m = model(&mut c, &key)?;
    let p = prompt(context, vibe);
    // Busy servers (5xx) usually clear in a moment: one quick retry before giving up.
    let text = match call(&c, &key, &m, &p) {
        Err(e) if e.starts_with('5') => { std::thread::sleep(std::time::Duration::from_millis(700)); call(&c, &key, &m, &p)? }
        r => r?,
    };
    Ok((parse(&text)?, m))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn parses_json_and_junk() {
        assert_eq!(parse("{\"emojis\":[\"🚀\",\"🎉\",\"🙌\"]}").unwrap(), vec!["🚀", "🎉", "🙌"]);
        assert_eq!(parse("Sure! ```json\n{\"emojis\":[\"❤️\",\"❤️\",\"a\",\"👍🏽\",\"🇮🇳\"]}```").unwrap(),
                   vec!["❤️", "👍🏽", "🇮🇳"]);
        assert_eq!(parse("try 😂 or 🔥 maybe 💯").unwrap(), vec!["😂", "🔥", "💯"]);
        assert!(parse("{\"emojis\":[\"hi\"]}").unwrap().is_empty());
        assert_eq!(parse("{\"emojis\":[\"🎂\"]}").unwrap(), vec!["🎂"]);
    }
    #[test]
    fn prompt_keeps_tail() {
        let long = "x".repeat(800) + "END";
        assert!(prompt(&long, "").contains("END"));
        assert!(!prompt(&long, "").contains(&"x".repeat(MAX_CONTEXT_CHARS + 1)));
    }
}
