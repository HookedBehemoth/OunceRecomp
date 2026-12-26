//! `ounce probe`: whether this PC's GPU runs the direct back end. Loads libvulkan, picks the device the
//! back end picks (libs/src/vk/vk_main.cpp: the first discrete GPU of Vulkan 1.4, else the first of 1.4) and checks
//! what it needs: the renderer's own table, libs/src/vk/vk_needs.inc, and what vk_needs.cpp checks beside it. An item fails
//! when the back end ends the game without it. One line per item, for a front end:
//!
//! `@@probe <key> <pass|fail|warn|info> <value>`, then `@@probe verdict <pass|fail> <failed keys>`.

use std::ffi::{c_char, c_void, CStr};
use std::ptr::{null, null_mut};

type Fp = unsafe extern "C" fn();
type GetProc = unsafe extern "C" fn(*mut c_void, *const c_char) -> Option<Fp>;

const API_1_3: u32 = (1 << 22) | (3 << 12);
const API_1_4: u32 = (1 << 22) | (4 << 12);
const GB: u64 = 1 << 30;
/// below this the game may not keep its textures (the back end does not check); from `RECOMMENDED` it has room for
/// its caches
const MIN_VRAM: u64 = 8 * GB;
const RECOMMENDED_VRAM: u64 = 10 * GB;
/// what the renderer needs of the driver, a row a line
const NEEDS: &str = include_str!("../../../libs/src/vk/vk_needs.inc");

// (the structure types: vulkan_core.h)
const ST_APP_INFO: u32 = 0;
const ST_INSTANCE_CI: u32 = 1;
const ST_PROPERTIES2: u32 = 1000059001;
const ST_DRIVER_PROPS: u32 = 1000196000;
const ST_V12_PROPS: u32 = 52;
const ST_SUBGROUP_PROPS: u32 = 1000094000;
const ST_SUBGROUP_SIZE_PROPS: u32 = 1000225000;
/// fragment, compute, task and mesh
const STAGES_AT_32: u32 = 0x10 | 0x20 | 0x40 | 0x80;

/// A row of the table: its kind and its arguments
struct Need(&'static str, Vec<&'static str>);

impl Need {
    fn number(&self, i: usize) -> usize {
        self.1[i].parse().expect("a number in vk_needs.inc")
    }
}

/// The table's rows
fn needs() -> Vec<Need> {
    NEEDS
        .lines()
        .filter_map(|l| l.strip_prefix("NEED_")?.strip_suffix(')')?.split_once('('))
        .map(|(kind, args)| Need(kind, args.split(',').map(str::trim).collect()))
        .collect()
}

/// A structure of Vulkan's as bytes: its type, the chain, and what follows
struct Raw(Vec<u64>);

impl Raw {
    fn new(s_type: u32, size: usize) -> Self {
        let mut v = vec![0u64; size.div_ceil(8)];
        v[0] = u64::from(s_type);
        Raw(v)
    }
    fn ptr(&mut self) -> *mut c_void {
        self.0.as_mut_ptr().cast()
    }
    fn chain(&mut self, next: *mut c_void) {
        self.0[1] = next as u64;
    }
    fn u32(&self, offset: usize) -> u32 {
        (self.0[offset / 8] >> (offset % 8 * 8)) as u32
    }
}

#[repr(C)]
struct AppInfo {
    s_type: u32,
    next: *const c_void,
    app: *const c_char,
    app_version: u32,
    engine: *const c_char,
    engine_version: u32,
    api: u32,
}

#[repr(C)]
struct InstanceCi {
    s_type: u32,
    next: *const c_void,
    flags: u32,
    app: *const AppInfo,
    layers: u32,
    layer_names: *const *const c_char,
    exts: u32,
    ext_names: *const *const c_char,
}

/// One requirement's line.
struct Item {
    key: &'static str,
    state: &'static str,
    value: String,
}

fn item(key: &'static str, ok: bool, value: impl Into<String>) -> Item {
    Item { key, state: if ok { "pass" } else { "fail" }, value: value.into() }
}

/// The loader's entry points; `None` when libvulkan is not there.
struct Vk {
    gipa: GetProc,
    instance: *mut c_void,
}

impl Vk {
    unsafe fn f<T>(&self, name: &CStr) -> Option<T> {
        // SAFETY: T is the function pointer type of `name` (the caller's)
        unsafe { (self.gipa)(self.instance, name.as_ptr()).map(|p| std::mem::transmute_copy::<Fp, T>(&p)) }
    }
}

/// A shared library by its system name, opened (dlopen; Windows: LoadLibrary): its handle, or null
#[cfg(unix)]
unsafe fn lib_open(name: &CStr) -> *mut c_void {
    libc::dlopen(name.as_ptr(), libc::RTLD_NOW | libc::RTLD_LOCAL)
}

#[cfg(windows)]
unsafe fn lib_open(name: &CStr) -> *mut c_void {
    windows_sys::Win32::System::LibraryLoader::LoadLibraryA(name.as_ptr() as *const u8) as *mut c_void
}

/// A symbol of a library lib_open opened, or null
#[cfg(unix)]
unsafe fn lib_sym(lib: *mut c_void, name: &CStr) -> *mut c_void {
    libc::dlsym(lib, name.as_ptr())
}

#[cfg(windows)]
unsafe fn lib_sym(lib: *mut c_void, name: &CStr) -> *mut c_void {
    windows_sys::Win32::System::LibraryLoader::GetProcAddress(lib as _, name.as_ptr() as *const u8).map_or(null_mut(), |f| f as *mut c_void)
}

/// The Vulkan loader's name (the one the back end opens, libs/src/vk/vk_main.cpp)
#[cfg(unix)]
const VULKAN: &CStr = c"libvulkan.so.1";
#[cfg(windows)]
const VULKAN: &CStr = c"vulkan-1.dll";

fn cstr(b: &[u8]) -> String {
    let n = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..n]).into_owned()
}

fn version(v: u32) -> String {
    format!("{}.{}.{}", v >> 22 & 0x7f, v >> 12 & 0x3ff, v & 0xfff)
}

/// Every check, in the order printed.
fn checks() -> Vec<Item> {
    let mut out = Vec::new();
    let loader = VULKAN.to_string_lossy();
    // SAFETY: a library opened and a symbol looked up by NUL-terminated names; the symbol is the loader's
    // vkGetInstanceProcAddr
    let lib = unsafe { lib_open(VULKAN) };
    if lib.is_null() {
        out.push(item("vulkan", false, format!("{loader} is not installed")));
        return out;
    }
    // SAFETY: as above
    let sym = unsafe { lib_sym(lib, c"vkGetInstanceProcAddr") };
    if sym.is_null() {
        out.push(item("vulkan", false, format!("{loader} has no vkGetInstanceProcAddr")));
        return out;
    }
    // SAFETY: the symbol is vkGetInstanceProcAddr
    let mut vk = Vk { gipa: unsafe { std::mem::transmute::<*mut c_void, GetProc>(sym) }, instance: null_mut() };
    // SAFETY: each function is called as vulkan_core.h declares it, with structures laid out as it does
    unsafe { device_checks(&mut vk, &mut out) };
    out
}

unsafe fn device_checks(vk: &mut Vk, out: &mut Vec<Item>) {
    type EnumVersion = unsafe extern "C" fn(*mut u32) -> i32;
    type CreateInstance = unsafe extern "C" fn(*const InstanceCi, *const c_void, *mut *mut c_void) -> i32;
    type DestroyInstance = unsafe extern "C" fn(*mut c_void, *const c_void);
    type EnumDevices = unsafe extern "C" fn(*mut c_void, *mut u32, *mut *mut c_void) -> i32;
    type GetProps = unsafe extern "C" fn(*mut c_void, *mut u8);
    type GetFeatures2 = unsafe extern "C" fn(*mut c_void, *mut c_void);
    type EnumExts = unsafe extern "C" fn(*mut c_void, *const c_char, *mut u32, *mut u8) -> i32;
    type GetQueues = unsafe extern "C" fn(*mut c_void, *mut u32, *mut u8);
    unsafe {
        let mut loader = 1 << 22;
        if let Some(f) = vk.f::<EnumVersion>(c"vkEnumerateInstanceVersion") {
            f(&mut loader);
        }
        out.push(item("loader", loader >= API_1_3, version(loader)));
        let Some(create) = vk.f::<CreateInstance>(c"vkCreateInstance") else {
            out.push(item("vulkan", false, "the loader has no vkCreateInstance"));
            return;
        };
        let app = AppInfo { s_type: ST_APP_INFO, next: null(), app: c"ounce-probe".as_ptr(), app_version: 0, engine: null(), engine_version: 0, api: API_1_4 };
        let ci = InstanceCi { s_type: ST_INSTANCE_CI, next: null(), flags: 0, app: &app, layers: 0, layer_names: null(), exts: 0, ext_names: null() };
        let r = create(&ci, null(), &mut vk.instance);
        if r != 0 {
            out.push(item("vulkan", false, format!("vkCreateInstance failed ({r}): no Vulkan driver")));
            return;
        }
        let destroy = vk.f::<DestroyInstance>(c"vkDestroyInstance");
        let (Some(enum_devs), Some(props), Some(props2), Some(mem), Some(feats2), Some(exts), Some(queues)) = (
            vk.f::<EnumDevices>(c"vkEnumeratePhysicalDevices"),
            vk.f::<GetProps>(c"vkGetPhysicalDeviceProperties"),
            vk.f::<GetProps>(c"vkGetPhysicalDeviceProperties2"),
            vk.f::<GetProps>(c"vkGetPhysicalDeviceMemoryProperties"),
            vk.f::<GetFeatures2>(c"vkGetPhysicalDeviceFeatures2"),
            vk.f::<EnumExts>(c"vkEnumerateDeviceExtensionProperties"),
            vk.f::<GetQueues>(c"vkGetPhysicalDeviceQueueFamilyProperties"),
        ) else {
            out.push(item("vulkan", false, "the instance lacks a Vulkan 1.1 function"));
            return;
        };
        let mut n = 0u32;
        enum_devs(vk.instance, &mut n, null_mut());
        let mut devs = vec![null_mut(); n as usize];
        enum_devs(vk.instance, &mut n, devs.as_mut_ptr());
        // (VkPhysicalDeviceProperties: apiVersion, driverVersion, vendorID, deviceID, deviceType, deviceName[256], ...)
        let mut best: Option<(usize, i32)> = None;
        let mut p = vec![0u8; 1024];
        for (i, &d) in devs.iter().enumerate() {
            props(d, p.as_mut_ptr());
            let api = u32::from_le_bytes(p[0..4].try_into().unwrap());
            let score = if api < API_1_4 { -1 } else if u32::from_le_bytes(p[16..20].try_into().unwrap()) == 2 { 2 } else { 0 };
            out.push(Item { key: "device", state: "info", value: format!("{i} {} (Vulkan {})", cstr(&p[20..276]), version(api)) });
            if best.is_none_or(|b| score > b.1) {
                best = Some((i, score));
            }
        }
        let Some((pick, score)) = best.filter(|b| b.1 >= 0) else {
            out.push(item("gpu", false, "no GPU whose driver has Vulkan 1.4: update the graphics driver"));
            if let Some(f) = destroy {
                f(vk.instance, null());
            }
            return;
        };
        let d = devs[pick];
        props(d, p.as_mut_ptr());
        let api = u32::from_le_bytes(p[0..4].try_into().unwrap());
        out.push(Item { key: "gpu", state: if score == 2 { "pass" } else { "warn" }, value: format!("{}{}", cstr(&p[20..276]), if score == 2 { "" } else { " (not a discrete GPU)" }) });
        out.push(item("api", api >= API_1_4, version(api)));
        // (VkPhysicalDeviceProperties2 with VkPhysicalDeviceDriverProperties: driverID, driverName[256], driverInfo[256])
        let mut drv = vec![0u8; 16 + 4 + 512 + 8];
        drv[0..4].copy_from_slice(&ST_DRIVER_PROPS.to_le_bytes());
        let mut p2 = vec![0u8; 16 + 1024];
        p2[0..4].copy_from_slice(&ST_PROPERTIES2.to_le_bytes());
        p2[8..16].copy_from_slice(&(drv.as_mut_ptr() as usize).to_le_bytes());
        props2(d, p2.as_mut_ptr());
        out.push(Item { key: "driver", state: "info", value: format!("{} {}", cstr(&drv[20..276]), cstr(&drv[276..532])) });
        // (VkPhysicalDeviceMemoryProperties: typeCount, 32 types of 8 bytes, heapCount, 16 heaps of {u64 size, u32 flags})
        let mut m = vec![0u8; 528];
        mem(d, m.as_mut_ptr());
        let heaps = u32::from_le_bytes(m[260..264].try_into().unwrap()) as usize;
        let vram = (0..heaps.min(16))
            .map(|h| (u64::from_le_bytes(m[264 + 16 * h..][..8].try_into().unwrap()), u32::from_le_bytes(m[272 + 16 * h..][..4].try_into().unwrap())))
            .filter(|h| h.1 & 1 != 0)
            .map(|h| h.0)
            .max()
            .unwrap_or(0);
        let gb = format!("{:.1} GB", vram as f64 / GB as f64);
        out.push(Item {
            key: "vram",
            state: if vram < RECOMMENDED_VRAM - GB / 2 { "warn" } else { "pass" },
            value: format!("{gb} ({}10 to 12 GB recommended)", if vram < MIN_VRAM - GB / 2 { "under 8 GB the textures may not fit; " } else { "" }),
        });
        // resizable BAR: a DEVICE_LOCAL | HOST_VISIBLE | HOST_COHERENT type in a heap of 1 GiB or more (libs/src/vk/vk_memory.cpp's
        // memory_init: the CPU-written pools live there; a UMA GPU, whose heaps are all of it, passes)
        let types = u32::from_le_bytes(m[0..4].try_into().unwrap()) as usize;
        let bar = (0..types.min(32))
            .map(|t| (u32::from_le_bytes(m[4 + 8 * t..][..4].try_into().unwrap()), u32::from_le_bytes(m[8 + 8 * t..][..4].try_into().unwrap()) as usize))
            .filter(|&(flags, heap)| flags & 0x7 == 0x7 && heap < heaps.min(16))
            .map(|(_, heap)| u64::from_le_bytes(m[264 + 16 * heap..][..8].try_into().unwrap()))
            .max()
            .unwrap_or(0);
        out.push(item("rebar", bar >= GB, if bar >= GB {
            format!("{:.1} GB of VRAM the CPU can map", bar as f64 / GB as f64)
        } else {
            format!("{} MB of VRAM the CPU can map: enable Resizable BAR (and Above 4G Decoding) in the firmware", bar >> 20)
        }));
        // the extensions
        let mut ne = 0u32;
        exts(d, null(), &mut ne, null_mut());
        let mut eb = vec![0u8; 260 * ne as usize];
        exts(d, null(), &mut ne, eb.as_mut_ptr());
        let names: Vec<String> = eb.chunks_exact(260).map(|e| cstr(&e[..256])).collect();
        let has = |n: &str| names.iter().any(|e| e == n);
        let missing = |names: Vec<String>, all: String| if names.is_empty() { all } else { format!("missing {}: update the graphics driver", names.join(" ")) };
        let table = needs();
        let of = |kind: &'static str| table.iter().filter(move |n| n.0 == kind);
        let absent: Vec<String> = of("EXTENSION")
            .map(|n| n.1[0])
            .filter(|&n| !has(n) && !(n == "VK_KHR_robustness2" && has("VK_EXT_robustness2")))
            .map(String::from)
            .collect();
        out.push(item("extensions", absent.is_empty(), missing(absent, format!("the {} the renderer uses", of("EXTENSION").count()))));
        // (every feature structure in one chain, VkPhysicalDeviceFeatures2 first; a driver leaves one it does not know at zero)
        let mut groups: Vec<(&str, Raw)> = of("GROUP").map(|n| (n.1[0], Raw::new(n.number(3) as u32, 16 + 4 * n.number(4)))).collect();
        let mut next = null_mut();
        for g in groups.iter_mut().rev() {
            g.1.chain(next);
            next = g.1.ptr();
        }
        feats2(d, next);
        let on = |group: &str, index: usize| groups.iter().find(|g| g.0 == group).expect("a group of vk_needs.inc").1.u32(16 + 4 * index) != 0;
        let mut absent: Vec<String> = of("CORE").filter(|n| !on("core", n.number(0))).map(|n| n.1[1].to_string()).collect();
        absent.extend(of("FEATURE").filter(|n| !on(n.1[0], n.number(1))).map(|n| n.1[2].to_string()));
        out.push(item("features", absent.is_empty(), missing(absent, format!("the {} the renderer uses", of("CORE").count() + of("FEATURE").count()))));
        // (the limits: VkPhysicalDeviceProperties lies at 16 in VkPhysicalDeviceProperties2)
        let mut size32 = Raw::new(ST_SUBGROUP_SIZE_PROPS, 32);
        let mut subgroup = Raw::new(ST_SUBGROUP_PROPS, 32);
        subgroup.chain(size32.ptr());
        let mut p12 = Raw::new(ST_V12_PROPS, 1024);
        p12.chain(subgroup.ptr());
        let mut p2 = Raw::new(ST_PROPERTIES2, 1040);
        p2.chain(p12.ptr());
        props2(d, p2.ptr().cast());
        let low: Vec<String> = of("LIMIT")
            .filter_map(|n| {
                let has = if n.1[0] == "VkPhysicalDeviceProperties" { p2.u32(16 + n.number(1)) } else { p12.u32(n.number(1)) };
                ((has as usize) < n.number(3)).then(|| format!("{} {has} < {}", n.1[2], n.1[3]))
            })
            .collect();
        out.push(item("limits", low.is_empty(), if low.is_empty() { format!("the {} the renderer needs", of("LIMIT").count()) } else { low.join(", ") }));
        // (vk_needs.cpp check_subgroups: 32 lanes, the only width or one that can be asked for)
        let (least, most, stages) = (size32.u32(16), size32.u32(20), size32.u32(28));
        let at_32 = (least, most) == (32, 32) || least <= 32 && most >= 32 && stages & STAGES_AT_32 == STAGES_AT_32;
        out.push(item("subgroups", at_32, format!("{least} to {most} lanes, a width can be asked for in stages {stages:#x}")));
        // the queues: graphics and compute in one family, and compute alone in another
        let mut nq = 0u32;
        queues(d, &mut nq, null_mut());
        let mut qb = vec![0u8; 24 * nq as usize];
        queues(d, &mut nq, qb.as_mut_ptr());
        let flags: Vec<u32> = qb.chunks_exact(24).map(|q| u32::from_le_bytes(q[..4].try_into().unwrap())).collect();
        out.push(item("graphics_queue", flags.iter().any(|f| f & 3 == 3), "a graphics and compute family"));
        out.push(item("compute_queue", flags.iter().any(|f| f & 3 == 2), "a compute family without graphics"));
        if let Some(f) = destroy {
            f(vk.instance, null());
        }
    }
}

/// Whether the back end would start on this PC: Err(the failed items) when it would not (no Vulkan, no GPU of 1.4)
pub fn device_ready() -> Result<(), String> {
    let failed: Vec<String> = checks().into_iter().filter(|i| i.state == "fail").map(|i| format!("{}: {}", i.key, i.value)).collect();
    if failed.is_empty() { Ok(()) } else { Err(failed.join("; ")) }
}

pub fn command() {
    let items = checks();
    let failed: Vec<&str> = items.iter().filter(|i| i.state == "fail").map(|i| i.key).collect();
    for i in &items {
        println!("@@probe {} {} {}", i.key, i.state, i.value);
    }
    println!("@@probe verdict {} {}", if failed.is_empty() { "pass" } else { "fail" }, failed.join(" "));
    std::process::exit(i32::from(!failed.is_empty()));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_row_of_the_table_is_read() {
        let table = needs();
        assert_eq!(table.len(), NEEDS.lines().filter(|l| l.starts_with("NEED_")).count());
        let groups: Vec<&str> = table.iter().filter(|n| n.0 == "GROUP").map(|n| n.1[0]).collect();
        for n in &table {
            match n.0 {
                "EXTENSION" => assert!(n.1[0].starts_with("VK_")),
                "GROUP" => assert!(n.number(3) > 0 && n.number(4) > 0),
                "CORE" => assert!(n.number(0) < 55),
                "FEATURE" => assert!(groups.contains(&n.1[0]) && n.number(1) < 64),
                "LIMIT" => assert!(n.number(1) % 4 == 0 && n.number(3) > 0),
                kind => panic!("a row of no known kind: {kind}"),
            }
        }
    }
}
