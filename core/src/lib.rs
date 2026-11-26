//! Shared core for every platform: AI providers, model picking, key storage, emoji history.
//! The native UIs call the C functions at the bottom; every call returns a JSON string.

mod ai;
mod local;
mod store;

use serde_json::{json, Value};
use std::ffi::{c_char, CStr, CString};

fn arg(p: *const c_char) -> String {
    if p.is_null() { return String::new(); }
    unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned()
}
fn out(v: Value) -> *mut c_char {
    CString::new(v.to_string()).unwrap_or_default().into_raw()
}

/// Free any string returned by this library.
#[no_mangle]
pub extern "C" fn ec_free(p: *mut c_char) {
    if !p.is_null() { unsafe { drop(CString::from_raw(p)) } }
}

/// Settings + whether each provider has a key saved: {"provider","model","ollama_url","theme","keys":{..}}
#[no_mangle]
pub extern "C" fn ec_settings_get() -> *mut c_char {
    let c = store::config();
    let keys: serde_json::Map<String, Value> = ai::PROVIDERS.iter()
        .map(|p| (p.to_string(), json!(store::key_get(p).is_some()))).collect();
    out(json!({"provider": c.provider, "model": c.model, "ollama_url": c.ollama_url,
               "theme": c.theme, "local_only": c.local_only, "popup_delay_ms": c.popup_delay_ms,
               "onboarded": c.onboarded, "shortcut_ai": c.shortcut_ai, "shortcut_local": c.shortcut_local,
               "autostart": c.autostart, "keys": keys}))
}

/// Save settings; a non-empty "key" field is stored in the system keyring for that provider.
#[no_mangle]
pub extern "C" fn ec_settings_set(json_in: *const c_char) -> *mut c_char {
    let v: Value = serde_json::from_str(&arg(json_in)).unwrap_or(json!({}));
    let mut c = store::config();
    if let Some(p) = v["provider"].as_str() { if p != c.provider { c.model = None; } c.provider = p.into(); }
    if let Some(u) = v["ollama_url"].as_str() { c.ollama_url = u.into(); }
    if let Some(t) = v["theme"].as_str() { c.theme = t.into(); }
    if let Some(b) = v["local_only"].as_bool() { c.local_only = b; }
    if let Some(d) = v["popup_delay_ms"].as_f64() { c.popup_delay_ms = d.clamp(0.0, 5000.0).round() as u32; }
    if let Some(b) = v["onboarded"].as_bool() { c.onboarded = b; }
    if let Some(b) = v["autostart"].as_bool() { c.autostart = b; }
    if let Some(t) = v["shortcut_ai"].as_str() { c.shortcut_ai = t.into(); }
    if let Some(t) = v["shortcut_local"].as_str() { c.shortcut_local = t.into(); }
    if let Some(k) = v["key"].as_str() {
        let k = k.trim();
        if !k.is_empty() {
            if let Err(e) = store::key_set(&c.provider, k) { return out(json!({"error": e})); }
            c.model = None;
        }
    }
    if v["forget_key"].as_bool() == Some(true) { store::key_delete(&c.provider); c.model = None; }
    store::save_config(&c);
    out(json!({"ok": true}))
}

/// Check the connection: picks the model and runs one tiny request. {"ok","model"} or {"error"}.
#[no_mangle]
pub extern "C" fn ec_test() -> *mut c_char {
    match ai::suggest("Just shipped the new build, finally!!", "") {
        Ok((emojis, model)) => out(json!({"ok": true, "model": model, "emojis": emojis})),
        Err(e) => out(json!({"error": e})),
    }
}

/// Three emojis for the text (last part) + optional vibe. {"emojis":[..], "source"} or {"error"}.
/// AI when one is connected and "Truly local" is off; the built-in word list when local, offline,
/// or the AI fails; the person's usual emojis fill whatever is left.
#[no_mangle]
pub extern "C" fn ec_suggest(context: *const c_char, vibe: *const c_char, force_local: bool) -> *mut c_char {
    let (context, vibe) = (arg(context), arg(vibe));
    if context.trim().is_empty() && vibe.trim().is_empty() {
        return out(json!({"emojis": store::top3(), "source": "usual"})); // nothing to go on
    }
    let local = || local::suggest(if vibe.trim().is_empty() { &context } else { &vibe });
    if force_local || store::config().local_only || !ai::ready() {
        return out(json!({"emojis": store::fill(local()), "source": "local"}));
    }
    match ai::suggest(&context, &vibe) {
        Ok((emojis, _)) => out(json!({"emojis": store::fill(emojis), "source": "ai"})),
        Err(e) => {
            let l = local();
            if l.is_empty() { out(json!({"error": e})) }
            else { out(json!({"emojis": store::fill(l), "source": "local", "note": "AI unavailable · matched locally"})) }
        }
    }
}

/// True when a provider is chosen and usable (key saved, or Ollama).
#[no_mangle]
pub extern "C" fn ec_ready() -> bool { ai::ready() }

/// Most-used emojis, padded with ❤️ 😂 👍 until there is history.
#[no_mangle]
pub extern "C" fn ec_top() -> *mut c_char { out(json!({"emojis": store::top3()})) }

#[no_mangle]
pub extern "C" fn ec_record(emoji: *const c_char) { store::record(&arg(emoji)); }
