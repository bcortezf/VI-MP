//! A tiny INI file: `[section]` and `key=value` lines, `;` or `#` comments. Keeps the order and the
//! comments of a file it rewrites.

use std::path::Path;

#[derive(Default, Debug, Clone)]
pub struct Ini {
    lines: Vec<String>,
}

fn section_of(line: &str) -> Option<&str> {
    let t = line.trim();
    t.strip_prefix('[')?.strip_suffix(']').map(str::trim)
}

fn pair_of(line: &str) -> Option<(&str, &str)> {
    let t = line.trim();
    if t.is_empty() || t.starts_with(';') || t.starts_with('#') || t.starts_with('[') {
        return None;
    }
    let (k, v) = t.split_once('=')?;
    Some((k.trim(), v.trim()))
}

impl Ini {
    pub fn load(path: &Path) -> Ini {
        let text = std::fs::read_to_string(path).unwrap_or_default();
        Ini::parse(&text)
    }

    pub fn parse(text: &str) -> Ini {
        Ini { lines: text.lines().map(str::to_string).collect() }
    }

    pub fn save(&self, path: &Path) -> std::io::Result<()> {
        if let Some(dir) = path.parent() {
            std::fs::create_dir_all(dir)?;
        }
        let mut text = self.lines.join("\r\n");
        text.push_str("\r\n");
        std::fs::write(path, text)
    }

    /// The (start, end) line range of a section's body; None if it is not there.
    fn body(&self, section: &str) -> Option<(usize, usize)> {
        let start = self.lines.iter().position(|l| section_of(l).is_some_and(|s| s.eq_ignore_ascii_case(section)))? + 1;
        let end = self.lines[start..].iter().position(|l| section_of(l).is_some()).map_or(self.lines.len(), |n| start + n);
        Some((start, end))
    }

    pub fn get(&self, section: &str, key: &str) -> Option<String> {
        let (a, b) = self.body(section)?;
        self.lines[a..b]
            .iter()
            .filter_map(|l| pair_of(l))
            .find(|(k, _)| k.eq_ignore_ascii_case(key))
            .map(|(_, v)| v.to_string())
            .filter(|v| !v.is_empty())
    }

    /// Every key=value of a section, in order.
    pub fn pairs(&self, section: &str) -> Vec<(String, String)> {
        let Some((a, b)) = self.body(section) else { return Vec::new() };
        self.lines[a..b].iter().filter_map(|l| pair_of(l)).map(|(k, v)| (k.to_string(), v.to_string())).collect()
    }

    pub fn set(&mut self, section: &str, key: &str, value: &str) {
        let line = format!("{key}={value}");
        match self.body(section) {
            Some((a, b)) => {
                if let Some(i) = (a..b).find(|&i| pair_of(&self.lines[i]).is_some_and(|(k, _)| k.eq_ignore_ascii_case(key))) {
                    self.lines[i] = line;
                } else {
                    // After the section's last non-empty line.
                    let mut at = b;
                    while at > a && self.lines[at - 1].trim().is_empty() {
                        at -= 1;
                    }
                    self.lines.insert(at, line);
                }
            }
            None => {
                if self.lines.last().is_some_and(|l| !l.trim().is_empty()) {
                    self.lines.push(String::new());
                }
                self.lines.push(format!("[{section}]"));
                self.lines.push(line);
            }
        }
    }

    /// Removes a key (every line of it, if it was written twice); true if it was there.
    pub fn remove(&mut self, section: &str, key: &str) -> bool {
        let Some((a, b)) = self.body(section) else { return false };
        let before = self.lines.len();
        let mut i = a;
        let mut end = b;
        while i < end {
            if pair_of(&self.lines[i]).is_some_and(|(k, _)| k.eq_ignore_ascii_case(key)) {
                self.lines.remove(i);
                end -= 1;
            } else {
                i += 1;
            }
        }
        self.lines.len() != before
    }

    /// Removes every key=value of a section (its comments stay); how many there were.
    pub fn clear(&mut self, section: &str) -> usize {
        let Some((a, b)) = self.body(section) else { return 0 };
        let before = self.lines.len();
        let kept: Vec<String> = self.lines.drain(a..b).filter(|l| pair_of(l).is_none()).collect();
        self.lines.splice(a..a, kept);
        before - self.lines.len()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_sets_and_keeps_comments() {
        let mut i = Ini::parse("; hello\n[vimp]\nlarp = C:\\x\n\n[servers]\nHome=1.2.3.4:7788\n");
        assert_eq!(i.get("vimp", "LARP").as_deref(), Some("C:\\x"));
        assert_eq!(i.get("vimp", "name"), None);
        i.set("vimp", "name", "Alex");
        i.set("servers", "Friend", "5.6.7.8");
        i.set("nueva", "a", "1");
        assert_eq!(i.get("vimp", "name").as_deref(), Some("Alex"));
        assert_eq!(i.pairs("servers").len(), 2);
        assert!(i.remove("servers", "home"));
        assert_eq!(i.pairs("servers"), vec![("Friend".to_string(), "5.6.7.8".to_string())]);
        assert!(i.lines[0].starts_with("; hello"));
        assert_eq!(i.get("nueva", "a").as_deref(), Some("1"));
    }

    #[test]
    fn removes_every_copy_and_clears_a_section() {
        let mut i = Ini::parse("[manual]\n; mine\n1.2.3.4:7788=A\n5.6.7.8:7788=\n1.2.3.4:7788=again\n[recent]\nx:1=2\n");
        assert!(i.remove("manual", "1.2.3.4:7788"));
        assert_eq!(i.pairs("manual"), vec![("5.6.7.8:7788".to_string(), String::new())]);
        assert!(!i.remove("manual", "1.2.3.4:7788"));
        i.set("manual", "9.9.9.9:7788", "");
        assert_eq!(i.clear("manual"), 2);
        assert!(i.pairs("manual").is_empty());
        assert_eq!(i.pairs("recent").len(), 1);
        assert!(i.lines.iter().any(|l| l == "; mine"));
        assert_eq!(i.clear("nothing"), 0);
    }
}
