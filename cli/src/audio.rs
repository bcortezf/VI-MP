//! The microphone and the speakers, for the Settings screen: Windows' list of them, a live level of the
//! microphone (and hearing yourself through the speakers), and a test chime. The ids are Windows' endpoint
//! ids, the same ones vimp.asi keeps in vimp.ini (voice_input_device, voice_output_device), and it opens
//! them the same way: waveIn and waveOut at 48 kHz, 16-bit.
//!
//! Std only: winmm and the few COM calls (IMMDeviceEnumerator) are declared here.
#![allow(non_snake_case, clippy::upper_case_acronyms)]

use std::ffi::c_void;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::thread::JoinHandle;
use std::time::Duration;

pub const RATE: u32 = 48_000;
const FRAME: usize = 960; // 20 ms

/// An audio device: Windows' endpoint id and its name ("Headset Microphone (Arctis 7)").
#[derive(Debug, Clone, PartialEq)]
pub struct Device {
    pub id: String,
    pub name: String,
    pub default: bool,
}

// ---- winmm ------------------------------------------------------------------------------------------

#[repr(C, packed(1))]
struct WaveFormatEx {
    tag: u16,
    channels: u16,
    rate: u32,
    bytes_per_s: u32,
    block_align: u16,
    bits: u16,
    extra: u16,
}

#[repr(C)]
struct WaveHdr {
    data: *mut u8,
    len: u32,
    recorded: u32,
    user: usize,
    flags: u32,
    loops: u32,
    next: *mut WaveHdr,
    reserved: usize,
}

const WAVE_MAPPER: u32 = 0xFFFF_FFFF;
const WHDR_DONE: u32 = 1;
const DRV_QUERYFUNCTIONINSTANCEID: u32 = 0x0800 + 17;
const DRV_QUERYFUNCTIONINSTANCEIDSIZE: u32 = 0x0800 + 18;

#[link(name = "winmm")]
extern "system" {
    fn waveInGetNumDevs() -> u32;
    fn waveOutGetNumDevs() -> u32;
    fn waveInMessage(h: isize, msg: u32, p1: usize, p2: usize) -> u32;
    fn waveOutMessage(h: isize, msg: u32, p1: usize, p2: usize) -> u32;
    fn waveInOpen(h: *mut isize, dev: u32, fmt: *const WaveFormatEx, cb: usize, inst: usize, flags: u32) -> u32;
    fn waveInPrepareHeader(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveInUnprepareHeader(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveInAddBuffer(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveInStart(h: isize) -> u32;
    fn waveInReset(h: isize) -> u32;
    fn waveInClose(h: isize) -> u32;
    fn waveOutOpen(h: *mut isize, dev: u32, fmt: *const WaveFormatEx, cb: usize, inst: usize, flags: u32) -> u32;
    fn waveOutPrepareHeader(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveOutUnprepareHeader(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveOutWrite(h: isize, hdr: *mut WaveHdr, size: u32) -> u32;
    fn waveOutReset(h: isize) -> u32;
    fn waveOutClose(h: isize) -> u32;
}

fn mono16() -> WaveFormatEx {
    WaveFormatEx { tag: 1, channels: 1, rate: RATE, bytes_per_s: RATE * 2, block_align: 2, bits: 16, extra: 0 }
}

const HDR: u32 = std::mem::size_of::<WaveHdr>() as u32;

fn done(h: &WaveHdr) -> bool {
    // winmm sets the flag from its own thread.
    unsafe { std::ptr::read_volatile(&h.flags) & WHDR_DONE != 0 }
}

/// The waveIn (or waveOut) number of an endpoint id; WAVE_MAPPER (Windows' default) for "" or one not there.
pub fn wave_number(input: bool, id: &str) -> u32 {
    if id.is_empty() {
        return WAVE_MAPPER;
    }
    let n = unsafe { if input { waveInGetNumDevs() } else { waveOutGetNumDevs() } };
    for i in 0..n {
        let msg = |m: u32, p1: usize, p2: usize| unsafe { if input { waveInMessage(i as isize, m, p1, p2) } else { waveOutMessage(i as isize, m, p1, p2) } };
        let mut size: u32 = 0;
        if msg(DRV_QUERYFUNCTIONINSTANCEIDSIZE, &mut size as *mut u32 as usize, 0) != 0 || !(2..=4096).contains(&size) {
            continue;
        }
        let mut buf = vec![0u16; size as usize / 2 + 1];
        if msg(DRV_QUERYFUNCTIONINSTANCEID, buf.as_mut_ptr() as usize, size as usize) == 0 && from_wide(buf.as_ptr()) == id {
            return i;
        }
    }
    WAVE_MAPPER
}

fn from_wide(p: *const u16) -> String {
    if p.is_null() {
        return String::new();
    }
    let mut n = 0;
    unsafe {
        while *p.add(n) != 0 {
            n += 1;
        }
        String::from_utf16_lossy(std::slice::from_raw_parts(p, n))
    }
}

// ---- the device list (COM) -----------------------------------------------------------------------------

#[repr(C)]
struct Guid(u32, u16, u16, [u8; 8]);

#[repr(C)]
struct PropertyKey {
    fmtid: Guid,
    pid: u32,
}

#[repr(C)]
struct PropVariant {
    vt: u16,
    r: [u16; 3],
    val: *mut u16,
    pad: usize,
}

const CLSID_MMDEVICEENUMERATOR: Guid = Guid(0xBCDE0395, 0xE52F, 0x467C, [0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E]);
const IID_IMMDEVICEENUMERATOR: Guid = Guid(0xA95664D2, 0x9614, 0x4F35, [0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6]);
const PKEY_DEVICE_FRIENDLYNAME: PropertyKey =
    PropertyKey { fmtid: Guid(0xa45c254e, 0xdf1c, 0x4efd, [0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0]), pid: 14 };
const VT_LPWSTR: u16 = 31;

#[link(name = "ole32")]
extern "system" {
    fn CoInitializeEx(reserved: *mut c_void, flags: u32) -> i32;
    fn CoUninitialize();
    fn CoCreateInstance(clsid: *const Guid, outer: *mut c_void, ctx: u32, iid: *const Guid, out: *mut *mut c_void) -> i32;
    fn CoTaskMemFree(p: *mut c_void);
    fn PropVariantClear(p: *mut PropVariant) -> i32;
}

/// Calls entry `n` of a COM object's vtable.
unsafe fn vt(obj: *mut c_void, n: usize) -> *const c_void {
    let table = *(obj as *const *const *const c_void);
    *table.add(n)
}

unsafe fn release(obj: *mut c_void) {
    let f: extern "system" fn(*mut c_void) -> u32 = std::mem::transmute(vt(obj, 2));
    f(obj);
}

/// An IMMDevice's id and name.
unsafe fn describe(dev: *mut c_void) -> Device {
    let mut d = Device { id: String::new(), name: String::new(), default: false };
    let get_id: extern "system" fn(*mut c_void, *mut *mut u16) -> i32 = std::mem::transmute(vt(dev, 5));
    let mut id: *mut u16 = std::ptr::null_mut();
    if get_id(dev, &mut id) >= 0 {
        d.id = from_wide(id);
        CoTaskMemFree(id as *mut c_void);
    }
    let open: extern "system" fn(*mut c_void, u32, *mut *mut c_void) -> i32 = std::mem::transmute(vt(dev, 4));
    let mut store: *mut c_void = std::ptr::null_mut();
    if open(dev, 0, &mut store) >= 0 && !store.is_null() {
        let get: extern "system" fn(*mut c_void, *const PropertyKey, *mut PropVariant) -> i32 = std::mem::transmute(vt(store, 5));
        let mut v = PropVariant { vt: 0, r: [0; 3], val: std::ptr::null_mut(), pad: 0 };
        if get(store, &PKEY_DEVICE_FRIENDLYNAME, &mut v) >= 0 && v.vt == VT_LPWSTR {
            d.name = from_wide(v.val);
        }
        PropVariantClear(&mut v);
        release(store);
    }
    if d.name.is_empty() {
        d.name = d.id.clone();
    }
    d
}

fn enumerate(input: bool) -> Vec<Device> {
    let mut out = Vec::new();
    unsafe {
        let co = CoInitializeEx(std::ptr::null_mut(), 0); // COINIT_MULTITHREADED
        let mut en: *mut c_void = std::ptr::null_mut();
        if CoCreateInstance(&CLSID_MMDEVICEENUMERATOR, std::ptr::null_mut(), 0x17, &IID_IMMDEVICEENUMERATOR, &mut en) >= 0 && !en.is_null() {
            let flow = if input { 1 } else { 0 }; // eCapture, eRender
            let mut def = String::new();
            let get_default: extern "system" fn(*mut c_void, u32, u32, *mut *mut c_void) -> i32 = std::mem::transmute(vt(en, 4));
            let mut dev: *mut c_void = std::ptr::null_mut();
            if get_default(en, flow, 0, &mut dev) >= 0 && !dev.is_null() {
                def = describe(dev).id;
                release(dev);
            }
            let enum_all: extern "system" fn(*mut c_void, u32, u32, *mut *mut c_void) -> i32 = std::mem::transmute(vt(en, 3));
            let mut all: *mut c_void = std::ptr::null_mut();
            if enum_all(en, flow, 1, &mut all) >= 0 && !all.is_null() {
                let count: extern "system" fn(*mut c_void, *mut u32) -> i32 = std::mem::transmute(vt(all, 3));
                let item: extern "system" fn(*mut c_void, u32, *mut *mut c_void) -> i32 = std::mem::transmute(vt(all, 4));
                let mut n = 0u32;
                count(all, &mut n);
                for i in 0..n {
                    let mut dev: *mut c_void = std::ptr::null_mut();
                    if item(all, i, &mut dev) < 0 || dev.is_null() {
                        continue;
                    }
                    let mut d = describe(dev);
                    release(dev);
                    d.default = d.id == def;
                    if d.default {
                        out.insert(0, d);
                    } else {
                        out.push(d);
                    }
                }
                release(all);
            }
            release(en);
        }
        if co >= 0 {
            CoUninitialize();
        }
    }
    out
}

/// The active microphones (or speakers and headphones), Windows' default first. On a thread of its own,
/// so COM is as we want it whatever the caller's thread has.
pub fn devices(input: bool) -> Vec<Device> {
    std::thread::spawn(move || enumerate(input)).join().unwrap_or_default()
}

// ---- the microphone test --------------------------------------------------------------------------------

/// The microphone, open while the Settings screen tests it: its loudness (RMS 0..1, after `gain`) goes to
/// `level` every 20 ms; with `monitor` it also plays on the speakers.
pub struct MicTest {
    run: Arc<AtomicBool>,
    thread: Option<JoinHandle<()>>,
}

impl MicTest {
    pub fn start(input: &str, output: &str, monitor: bool, gain: f32, level: Box<dyn Fn(f32) + Send>) -> Result<MicTest, String> {
        let run = Arc::new(AtomicBool::new(true));
        let (input, output) = (input.to_string(), output.to_string());
        let (tx, rx) = std::sync::mpsc::channel();
        let r = run.clone();
        let thread = std::thread::spawn(move || mic_loop(&input, &output, monitor, gain, &r, &*level, tx));
        match rx.recv_timeout(Duration::from_secs(3)) {
            Ok(Ok(())) => Ok(MicTest { run, thread: Some(thread) }),
            Ok(Err(e)) => Err(e),
            Err(_) => Err("the microphone did not answer".into()),
        }
    }
}

impl Drop for MicTest {
    fn drop(&mut self) {
        self.run.store(false, Ordering::SeqCst);
        if let Some(t) = self.thread.take() {
            let _ = t.join();
        }
    }
}

fn rms(s: &[i16]) -> f32 {
    let sum: f64 = s.iter().map(|&x| (x as f64) * (x as f64)).sum();
    ((sum / s.len().max(1) as f64).sqrt() / 32768.0) as f32
}

fn mic_loop(input: &str, output: &str, monitor: bool, gain: f32, run: &AtomicBool, level: &dyn Fn(f32), ready: std::sync::mpsc::Sender<Result<(), String>>) {
    const N_IN: usize = 4;
    const N_OUT: usize = 4;
    let fmt = mono16();
    let mut wi: isize = 0;
    if unsafe { waveInOpen(&mut wi, wave_number(true, input), &fmt, 0, 0, 0) } != 0 {
        let _ = ready.send(Err("cannot open the microphone (is it connected, and may apps use it? Windows: Privacy > Microphone)".into()));
        return;
    }
    let mut wo: isize = 0;
    if monitor && unsafe { waveOutOpen(&mut wo, wave_number(false, output), &fmt, 0, 0, 0) } != 0 {
        wo = 0;
    }
    let mut in_buf = vec![[0i16; FRAME]; N_IN];
    let mut out_buf = vec![[0i16; FRAME]; N_OUT];
    let mut in_hdr: Vec<WaveHdr> = (0..N_IN)
        .map(|i| WaveHdr { data: in_buf[i].as_mut_ptr() as *mut u8, len: (FRAME * 2) as u32, recorded: 0, user: 0, flags: 0, loops: 0, next: std::ptr::null_mut(), reserved: 0 })
        .collect();
    let mut out_hdr: Vec<WaveHdr> = (0..N_OUT)
        .map(|i| WaveHdr { data: out_buf[i].as_mut_ptr() as *mut u8, len: (FRAME * 2) as u32, recorded: 0, user: 0, flags: WHDR_DONE, loops: 0, next: std::ptr::null_mut(), reserved: 0 })
        .collect();
    unsafe {
        for h in in_hdr.iter_mut() {
            waveInPrepareHeader(wi, h, HDR);
            waveInAddBuffer(wi, h, HDR);
        }
        if wo != 0 {
            for h in out_hdr.iter_mut() {
                waveOutPrepareHeader(wo, h, HDR);
                h.flags |= WHDR_DONE;
            }
        }
        waveInStart(wi);
    }
    let _ = ready.send(Ok(()));
    while run.load(Ordering::SeqCst) {
        std::thread::sleep(Duration::from_millis(5));
        for i in 0..N_IN {
            if !done(&in_hdr[i]) {
                continue;
            }
            let n = (in_hdr[i].recorded as usize / 2).min(FRAME);
            let frame: Vec<i16> = in_buf[i][..n].iter().map(|&x| (x as f32 * gain).clamp(-32768.0, 32767.0) as i16).collect();
            if n > 0 {
                level(rms(&frame));
            }
            if wo != 0 {
                if let Some(j) = (0..N_OUT).find(|&j| done(&out_hdr[j])) {
                    out_buf[j][..n].copy_from_slice(&frame);
                    out_hdr[j].len = (n * 2) as u32;
                    out_hdr[j].flags &= !WHDR_DONE;
                    unsafe { waveOutWrite(wo, &mut out_hdr[j], HDR) };
                }
            }
            in_hdr[i].flags &= !WHDR_DONE;
            unsafe { waveInAddBuffer(wi, &mut in_hdr[i], HDR) };
        }
    }
    unsafe {
        waveInReset(wi);
        for h in in_hdr.iter_mut() {
            waveInUnprepareHeader(wi, h, HDR);
        }
        waveInClose(wi);
        if wo != 0 {
            waveOutReset(wo);
            for h in out_hdr.iter_mut() {
                waveOutUnprepareHeader(wo, h, HDR);
            }
            waveOutClose(wo);
        }
    }
    level(0.0);
}

// ---- the test chime ---------------------------------------------------------------------------------------

/// The chime vimp.asi plays from its settings menu: E5 then A5, 300 ms each with soft edges.
pub fn chime() -> Vec<i16> {
    let note = RATE as usize * 3 / 10;
    let gap = RATE as usize / 20;
    let mut out = vec![0i16; 2 * note + gap];
    for (k, f) in [(0usize, 659.25f32), (note + gap, 880.0)] {
        for i in 0..note {
            let env = (i as f32 / 480.0).min(1.0) * ((note - i) as f32 / 2400.0).min(1.0);
            out[k + i] = (0.3 * env * (std::f32::consts::TAU * f * i as f32 / RATE as f32).sin() * 32767.0) as i16;
        }
    }
    out
}

/// Plays the chime on `output` ("" for Windows' default) and returns once it has played.
pub fn play_test(output: &str) -> Result<(), String> {
    let fmt = mono16();
    let mut wo: isize = 0;
    if unsafe { waveOutOpen(&mut wo, wave_number(false, output), &fmt, 0, 0, 0) } != 0 {
        return Err("cannot open the speakers".into());
    }
    let mut pcm = chime();
    let mut h = WaveHdr { data: pcm.as_mut_ptr() as *mut u8, len: (pcm.len() * 2) as u32, recorded: 0, user: 0, flags: 0, loops: 0, next: std::ptr::null_mut(), reserved: 0 };
    unsafe {
        waveOutPrepareHeader(wo, &mut h, HDR);
        waveOutWrite(wo, &mut h, HDR);
    }
    for _ in 0..300 {
        if done(&h) {
            break;
        }
        std::thread::sleep(Duration::from_millis(10));
    }
    unsafe {
        waveOutReset(wo);
        waveOutUnprepareHeader(wo, &mut h, HDR);
        waveOutClose(wo);
    }
    Ok(())
}

/// A loudness as 0..1 for the page's meter, as vimp.asi shows it: -54 dB (nothing) to -6 dB.
pub fn meter(rms: f32) -> f32 {
    if rms <= 0.0 {
        return 0.0;
    }
    ((20.0 * rms.log10() + 54.0) / 48.0).clamp(0.0, 1.0)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_chime_is_two_notes_with_a_gap() {
        let c = chime();
        assert_eq!(c.len(), 2 * 14_400 + 2_400);
        let note = &c[1_000..13_000];
        let peak = note.iter().map(|x| x.unsigned_abs()).max().unwrap();
        assert!((9_000..=10_000).contains(&peak), "{peak}");
        assert!(c[14_500..16_700].iter().all(|&x| x == 0), "silent between the notes");
    }

    #[test]
    fn the_meter_matches_the_game() {
        assert_eq!(meter(0.0), 0.0);
        assert!((meter(0.5) - 1.0).abs() < 0.03);
        assert!(meter(0.002) < 0.01);
        assert!(meter(0.05) > 0.5 && meter(0.05) < 0.6);
    }

    #[test]
    fn an_unknown_device_is_the_default() {
        assert_eq!(wave_number(true, ""), WAVE_MAPPER);
        assert_eq!(wave_number(false, "{0.0.0.00000000}.{nothing-here}"), WAVE_MAPPER);
    }
}
