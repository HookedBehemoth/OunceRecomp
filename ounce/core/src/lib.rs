//! ounce-core: what `ounce` and its window share, with no LLVM in it. The user's config file (`config`), the games
//! of a checkout (`games`) and its functions' names (`labels`), the code between libs and the game (`boundary`), where a build and a run write (`layout`) and a game run (`run`).

pub mod boundary;
pub mod config;
pub mod dirs;
pub mod games;
pub mod labels;
pub mod layout;
pub mod run;
pub mod sys;
