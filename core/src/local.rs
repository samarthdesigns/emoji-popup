//! "Truly local" suggestions: no network. Looks up the last words of the text in a built-in
//! word -> emoji map (data/words.tsv, built by tools/build_words.py from emojilib + Unicode CLDR
//! + a hand-written slang list).
use std::collections::HashMap;
use std::sync::OnceLock;

static WORDS: &str = include_str!("../data/words.tsv");

fn map() -> &'static HashMap<&'static str, Vec<&'static str>> {
    static M: OnceLock<HashMap<&'static str, Vec<&'static str>>> = OnceLock::new();
    M.get_or_init(|| {
        WORDS.lines().filter(|l| !l.starts_with('#'))
            .filter_map(|l| l.split_once('\t'))
            .map(|(w, es)| (w, es.split(' ').filter(|e| !e.is_empty()).collect()))
            .collect()
    })
}

/// Collapse letter runs: "soooo" -> "soo" (and later "so").
fn squeeze(w: &str, keep: usize) -> String {
    let mut out = String::new();
    let (mut last, mut run) = ('\0', 0);
    for c in w.chars() {
        if c == last { run += 1; } else { last = c; run = 1; }
        if run <= keep { out.push(c); }
    }
    out
}

/// Ways to spell a word that might be in the map, most exact first.
fn candidates(raw: &str) -> Vec<String> {
    let w = raw.to_lowercase();
    let mut c = vec![w.clone()];
    let bare: String = w.trim_matches(|ch: char| !ch.is_alphanumeric()).replace('\'', "");
    if bare.is_empty() { return c; }
    // laughter in any length: haha, hahaha, hehe, lolol, lmaooo
    let sq = squeeze(&bare, 1);
    if bare.len() >= 4 && bare.chars().all(|ch| "ha".contains(ch)) { c.push("haha".into()); }
    if bare.len() >= 4 && bare.chars().all(|ch| "he".contains(ch)) { c.push("hehe".into()); }
    for v in [bare.clone(), squeeze(&bare, 2), sq.clone()] {
        c.push(v.clone());
        for (suf, rep) in [("ies", "y"), ("ing", ""), ("ing", "e"), ("ed", ""), ("ed", "e"), ("es", ""), ("s", "")] {
            if v.len() > suf.len() + 2 && v.ends_with(suf) { c.push(format!("{}{}", &v[..v.len() - suf.len()], rep)); }
        }
    }
    if sq.starts_with("lo") && sq.ends_with('l') && sq.len() >= 3 { c.push("lol".into()); }
    if sq.starts_with("lmao") { c.push("lmao".into()); }
    c.dedup();
    c
}

fn lookup(word: &str) -> Option<&'static Vec<&'static str>> {
    candidates(word).iter().find_map(|k| map().get(k.as_str()))
}

/// Up to 3 emojis: the best one for each of the last words that map to something, newest word first.
/// If fewer than 3 words match, the matched words' second choices fill in.
pub fn suggest(text: &str) -> Vec<String> {
    let words: Vec<&str> = text.split_whitespace().rev().take(40).collect();
    let hits: Vec<&Vec<&str>> = words.iter().filter_map(|w| lookup(w)).collect();
    let mut out: Vec<String> = Vec::new();
    for rank in 0..3 {
        for h in &hits {
            if let Some(e) = h.get(rank) {
                if !out.iter().any(|x| x == e) { out.push(e.to_string()); }
                if out.len() == 3 { return out; }
            }
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::suggest;
    #[test]
    fn finds_last_words() {
        assert_eq!(suggest("Happy birthday Priya!! hope it's amazing"), vec!["🤩", "🤞", "🎂"]);
        assert_eq!(suggest("lmaooo that's hilarious"), vec!["🤣", "😂", "💀"]);
        assert!(suggest("asdf qwer zxcv").is_empty());
        assert_eq!(suggest("going to the beaches"), vec!["🏖️", "🌊", "☀️"]);
        assert_eq!(suggest("hahahaha")[0], "😂");
        assert_eq!(suggest("I love pizza :)").len(), 3);
    }
}
