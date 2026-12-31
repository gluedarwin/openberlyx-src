//! OpenBerlyx implements processes but not pthreads. Keep finite UI work on the
//! event loop. Drain the queue after the editors release their model locks.
use std::{
    cell::RefCell,
    collections::VecDeque,
    panic::{AssertUnwindSafe, catch_unwind},
    rc::Rc,
};

type Job = Box<dyn FnOnce()>;
thread_local! {
    static QUEUE: RefCell<VecDeque<Job>> = RefCell::new(VecDeque::new());
    static WINDOW: std::cell::Cell<bool> = const { std::cell::Cell::new(false) };
}
pub fn attach() {
    WINDOW.set(true);
}
fn next() -> bool {
    let job = QUEUE.with_borrow_mut(VecDeque::pop_front);
    if let Some(work) = job {
        work();
        true
    } else {
        false
    }
}
pub fn drain() -> bool {
    let mut any = false;
    for _ in 0..32 {
        if !next() {
            break;
        }
        any = true;
    }
    any
}
pub struct JoinHandle<T>(Rc<RefCell<Option<std::thread::Result<T>>>>);
impl<T> JoinHandle<T> {
    pub fn is_finished(&self) -> bool {
        self.0.borrow().is_some()
    }
    pub fn join(self) -> std::thread::Result<T> {
        while !self.is_finished() && next() {}
        self.0.borrow_mut().take().expect("job not scheduled")
    }
}
pub fn spawn<T: 'static>(f: impl FnOnce() -> T + 'static) -> JoinHandle<T> {
    let handle = JoinHandle(Rc::new(RefCell::new(None)));
    let slot = handle.0.clone();
    let run = move || {
        *slot.borrow_mut() = Some(catch_unwind(AssertUnwindSafe(f)));
    };
    if WINDOW.get() {
        QUEUE.with_borrow_mut(|q| q.push_back(Box::new(run)));
    } else {
        run();
    }
    handle
}
pub struct Builder;
impl Builder {
    pub fn new() -> Self {
        Self
    }
    pub fn name(self, _: String) -> Self {
        self
    }
    pub fn stack_size(self, _: usize) -> Self {
        self
    }
    pub fn spawn<T: 'static>(
        self,
        f: impl FnOnce() -> T + 'static,
    ) -> std::io::Result<JoinHandle<T>> {
        Ok(spawn(f))
    }
    pub fn spawn_scoped<T>(
        self,
        _: &std::thread::Scope<'_, '_>,
        f: impl FnOnce() -> T,
    ) -> std::io::Result<JoinHandle<T>> {
        Ok(JoinHandle(Rc::new(RefCell::new(Some(catch_unwind(
            AssertUnwindSafe(f),
        ))))))
    }
}

// A macro may need a response from a user form, permission prompt or the
// debugger. Retain its call stack across events on this same OS thread.
type Task = corosensei::Coroutine<(), (), ()>;
thread_local! {
    static MACROS: RefCell<Vec<Task>> = const { RefCell::new(Vec::new()) };
}
pub fn macro_task(run: impl FnOnce(&dyn Fn()) + 'static) -> std::io::Result<()> {
    let stack = corosensei::stack::DefaultStack::new(12 << 20)?;
    let task = Task::with_stack(stack, move |y, ()| run(&|| y.suspend(())));
    MACROS.with_borrow_mut(|m| m.push(task));
    Ok(())
}
pub fn resume_macros() -> bool {
    let mut tasks = MACROS.take();
    let n = tasks.len();
    tasks.retain_mut(|task| matches!(task.resume(()), corosensei::CoroutineResult::Yield(())));
    let finished = tasks.len() != n;
    MACROS.with_borrow_mut(|m| m.append(&mut tasks));
    finished
}
