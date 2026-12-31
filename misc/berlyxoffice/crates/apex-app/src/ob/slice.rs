//! The compositor only schedules a GUI client from OB_PRESENT to OB_PRESENT.
//! During first use, text shaping and language tables are built inside third
//! party code before it returns to the event loop. Poll at allocation points
//! during the first frame as well as at explicit UI boundaries. All drawing
//! here is stack-only. Never call egui, acquire a lock, or allocate inside
//! an allocation callback. The guest resumes the same single client thread.
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicBool, AtomicU32, AtomicU64, Ordering::Relaxed};

use super::{Message, paint};

struct GuestAllocator;
#[global_allocator]
static ALLOCATOR: GuestAllocator = GuestAllocator;
static ACTIVE: AtomicBool = AtomicBool::new(false);
static COUNT: AtomicU32 = AtomicU32::new(0);
static START: AtomicU64 = AtomicU64::new(0);
static WIDTH: AtomicU32 = AtomicU32::new(0);
static HEIGHT: AtomicU32 = AtomicU32::new(0);

fn millis() -> u64 {
    let mut t: libc::timespec = unsafe { std::mem::zeroed() };
    if unsafe { libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut t) } != 0 {
        return 0;
    }
    (t.tv_sec as u64)
        .wrapping_mul(1000)
        .wrapping_add(t.tv_nsec as u64 / 1000000)
}

pub(super) fn begin(event: &Message) {
    WIDTH.store(event.w as u32, Relaxed);
    HEIGHT.store(event.h as u32, Relaxed);
    START.store(millis(), Relaxed);
    ACTIVE.store(true, Relaxed);
}

pub(super) fn finish() {
    ACTIVE.store(false, Relaxed);
}

#[cold]
pub(super) fn checkpoint() {
    if !ACTIVE.load(Relaxed) || millis().saturating_sub(START.load(Relaxed)) < 135 {
        return;
    }
    ACTIVE.store(false, Relaxed);
    let draw = paint::loading(WIDTH.load(Relaxed) as i32, HEIGHT.load(Relaxed) as i32);
    let mut next = Message::default();
    // Both buffers outlive the suspension. Direct syscall keeps the allocator
    // independent of I/O error construction and runtime formatting.
    let rc = unsafe { libc::syscall(0x4f42, draw.as_ptr(), draw.len(), &mut next, 71usize, 0usize) };
    if rc >= 0 {
        begin(&next);
    }
}

#[inline]
fn poll() {
    if ACTIVE.load(Relaxed) && COUNT.fetch_add(1, Relaxed) & 127 == 0 {
        checkpoint();
    }
}

// SAFETY: allocations and matching deallocations delegate unchanged to the
// system allocator. No pointers or allocation state survive a callback.
unsafe impl GlobalAlloc for GuestAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        poll();
        unsafe { System.alloc(layout) }
    }
    unsafe fn alloc_zeroed(&self, layout: Layout) -> *mut u8 {
        poll();
        unsafe { System.alloc_zeroed(layout) }
    }
    unsafe fn dealloc(&self, ptr: *mut u8, layout: Layout) {
        unsafe { System.dealloc(ptr, layout) }
    }
    unsafe fn realloc(&self, ptr: *mut u8, layout: Layout, size: usize) -> *mut u8 {
        poll();
        unsafe { System.realloc(ptr, layout, size) }
    }
}
