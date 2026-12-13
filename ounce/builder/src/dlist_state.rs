//! A frame's state as its commands see it (ounce dlist): each distinct key ("tex:1:0", "rt", ...), value, list path
//! and uniform block's bytes kept once in the frame's table, and a command's state, owners and bytes rows of ids by
//! key, copied once at the first command after a change.

use std::collections::HashMap;
use std::sync::Arc;

/// What a key names, read once from it: a stage's binding ("tex:<stage>:<slot>", "ubo:...", "pc:<stage>:<offset>") or a
/// vertex input ("va:<attribute>", "vs:<stream>", "vb:<stream>")
#[derive(Default, Clone, Copy)]
pub struct KeyMeta {
    /// tex, smp, img, ubo, ssbo or pc, with a stage that reads as a number
    pub staged: Option<(Staged, u32)>,
    /// (the slot, 0 where it does not read as one)
    pub slot: usize,
    /// one of those kinds by its prefix alone ("tex:", ...)
    pub binding: bool,
    /// va, vs or vb, and the number after it
    pub vertex: Option<(u8, Option<u32>)>,
}

#[derive(Clone, Copy, PartialEq)]
pub enum Staged {
    Tex,
    Smp,
    Img,
    Ubo,
    Ssbo,
    Pc,
}

impl KeyMeta {
    fn of(key: &str) -> KeyMeta {
        let mut m = KeyMeta { binding: key.contains(':') && ["tex:", "smp:", "img:", "ubo:", "ssbo:", "pc:"].iter().any(|p| key.starts_with(p)), ..Default::default() };
        let mut w = key.split(':');
        if let (Some(kind), Some(stage)) = (w.next(), w.next().and_then(|s| s.parse::<u32>().ok())) {
            let k = match kind {
                "tex" => Some(Staged::Tex),
                "smp" => Some(Staged::Smp),
                "img" => Some(Staged::Img),
                "ubo" => Some(Staged::Ubo),
                "ssbo" => Some(Staged::Ssbo),
                "pc" => Some(Staged::Pc),
                _ => None,
            };
            m.staged = k.map(|k| (k, stage));
            m.slot = w.next().and_then(|s| s.parse().ok()).unwrap_or(0);
        }
        if let Some((kind, i)) = key.split_once(':') {
            if matches!(kind, "va" | "vs" | "vb") {
                m.vertex = Some((kind.as_bytes()[1], i.parse().ok()));
            }
        }
        m
    }
}

#[derive(Default)]
pub struct Table {
    /// (id 0 of each: none)
    names: Vec<Box<str>>,
    meta: Vec<KeyMeta>,
    ids: HashMap<Box<str>, u32>,
    vals: Vec<Arc<str>>,
    val_ids: HashMap<Arc<str>, u32>,
    blobs: Vec<Arc<[u8]>>,
    lists: Vec<Arc<str>>,
    list_ids: HashMap<Arc<str>, u32>,
    /// the key ids by name
    order: Vec<u32>,
}

fn intern<T: ?Sized + Eq + std::hash::Hash>(list: &mut Vec<Arc<T>>, ids: &mut HashMap<Arc<T>, u32>, v: &T, make: impl FnOnce() -> Arc<T>) -> u32 {
    if let Some(&id) = ids.get(v) {
        return id;
    }
    let r = make();
    let id = list.len() as u32;
    list.push(Arc::clone(&r));
    ids.insert(r, id);
    id
}

impl Table {
    pub fn new() -> Table {
        Table { names: vec!["".into()], meta: vec![KeyMeta::default()], vals: vec!["".into()], blobs: vec![Arc::from(&[][..])], lists: vec!["".into()], ..Default::default() }
    }

    pub fn key(&mut self, name: &str) -> u32 {
        if let Some(&id) = self.ids.get(name) {
            return id;
        }
        let id = self.names.len() as u32;
        self.names.push(name.into());
        self.meta.push(KeyMeta::of(name));
        self.ids.insert(name.into(), id);
        let at = self.order.partition_point(|&k| *self.names[k as usize] < *name);
        self.order.insert(at, id);
        id
    }

    pub fn id(&self, name: &str) -> Option<u32> {
        self.ids.get(name).copied()
    }

    pub fn name(&self, id: u32) -> &str {
        &self.names[id as usize]
    }

    pub fn meta(&self, id: u32) -> &KeyMeta {
        &self.meta[id as usize]
    }

    pub fn value(&self, id: u32) -> &str {
        &self.vals[id as usize]
    }

    pub fn val(&mut self, v: &str) -> u32 {
        intern(&mut self.vals, &mut self.val_ids, v, || Arc::from(v))
    }

    pub fn list(&mut self, path: &str) -> u32 {
        intern(&mut self.lists, &mut self.list_ids, path, || Arc::from(path))
    }

    pub fn list_path(&self, id: u32) -> &str {
        &self.lists[id as usize]
    }

    pub fn blob(&mut self, b: Arc<[u8]>) -> u32 {
        self.blobs.push(b);
        self.blobs.len() as u32 - 1
    }

    pub fn bytes(&self, id: u32) -> &Arc<[u8]> {
        &self.blobs[id as usize]
    }

    /// A command's row read: its keys' values
    pub fn view<'a>(&'a self, row: &'a [u32]) -> View<'a> {
        View { t: self, row }
    }
}

/// A row as it changes while the file is read, and the copy the commands since its last change share
#[derive(Default)]
pub struct Row {
    cur: Vec<u32>,
    copy: Option<Arc<[u32]>>,
}

impl Row {
    pub fn get(&self, id: u32) -> u32 {
        self.cur.get(id as usize).copied().unwrap_or(0)
    }

    pub fn set(&mut self, id: u32, v: u32) {
        if self.get(id) == v {
            return;
        }
        if self.cur.len() <= id as usize {
            self.cur.resize(id as usize + 1, 0);
        }
        self.cur[id as usize] = v;
        self.copy = None;
    }

    /// The ids of the keys it has
    pub fn present(&self) -> impl Iterator<Item = u32> + '_ {
        self.cur.iter().enumerate().filter(|x| *x.1 != 0).map(|x| x.0 as u32)
    }

    pub fn shared(&mut self) -> Arc<[u32]> {
        Arc::clone(self.copy.get_or_insert_with(|| Arc::from(&self.cur[..])))
    }
}

/// A command's state: its keys and values, by name
#[derive(Clone, Copy)]
pub struct View<'a> {
    t: &'a Table,
    row: &'a [u32],
}

impl<'a> View<'a> {
    pub fn at(&self, id: u32) -> u32 {
        self.row.get(id as usize).copied().unwrap_or(0)
    }

    pub fn get(&self, name: &str) -> Option<&'a str> {
        match self.at(self.t.id(name)?) {
            0 => None,
            v => Some(&self.t.vals[v as usize]),
        }
    }

    /// (key id, key, value) by key
    pub fn iter(&self) -> impl Iterator<Item = (u32, &'a str, &'a str)> + 'a {
        let (t, row) = (self.t, self.row);
        t.order.iter().filter_map(move |&id| match row.get(id as usize).copied().unwrap_or(0) {
            0 => None,
            v => Some((id, &*t.names[id as usize], &*t.vals[v as usize])),
        })
    }

    /// Those whose key starts with a prefix, by key
    pub fn prefixed(&self, pre: &'a str) -> impl Iterator<Item = (u32, &'a str, &'a str)> + 'a {
        let (t, row) = (self.t, self.row);
        let lo = t.order.partition_point(|&id| *t.names[id as usize] < *pre);
        t.order[lo..].iter().take_while(move |&&id| t.names[id as usize].starts_with(pre)).filter_map(move |&id| match row.get(id as usize).copied().unwrap_or(0) {
            0 => None,
            v => Some((id, &*t.names[id as usize], &*t.vals[v as usize])),
        })
    }
}
