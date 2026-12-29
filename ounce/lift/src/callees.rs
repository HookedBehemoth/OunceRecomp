//! What the lift knows of a call's target: the function behind a PLT stub, a constant answer, whether it is a function at all.
//! Every guest function has one signature (ir::ABI_ARGS, ABI_RESULTS), so a call asks nothing else of its callee.

use std::collections::HashMap;

#[derive(Debug, Default, Clone)]
pub struct Callees {
    /// (stub, target), by stub
    pub plt: Vec<(u64, u64)>,
    /// the entries of the lifted and the hooked functions, sorted
    pub entries: Vec<u64>,
    /// GUEST_ANSWER_SDK: {function: the constant x0 is answered with}
    pub answers: HashMap<u64, u64>,
    /// (number, inputs, results) of the declared SVCs (libs/include/guest/guest_SupervisorCalls.h), by number
    pub svcs: Vec<(u32, u32, u32)>,
}

impl Callees {
    /// the function a call of t reaches: PLT stubs followed, at most 4 steps
    pub fn callee(&self, mut t: u64) -> u64 {
        for _ in 0..4 {
            match self.plt.binary_search_by_key(&t, |p| p.0) {
                Ok(k) => t = self.plt[k].1,
                Err(_) => break,
            }
        }
        t
    }
    pub fn is_function(&self, a: u64) -> bool {
        self.entries.binary_search(&a).is_ok()
    }
    /// the declared SVC of a number: (inputs, results), registers x0 up; None: the lift stops there (hos_svc_stop)
    pub fn svc(&self, n: u32) -> Option<(u32, u32)> {
        self.svcs.binary_search_by_key(&n, |s| s.0).ok().map(|k| (self.svcs[k].1, self.svcs[k].2))
    }
}
