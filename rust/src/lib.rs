//! composer in Rust: the message box shared by gvoice-tui and at-claude, the text, the
//! cursor, wrapping and every editing key, converted from the Go package beside it
//! (ATT-95, ATT-52) one function at a time, each file from its Go namesake. It has no
//! terminal of its own: an app passes it keys and pastes, asks what to show, and draws
//! it where it wants, on a screen with `draw` or as text with `view`.
//!
//! Go's `composer.Box` is [`MessageBox`] (a Rust `Box` would hide the standard one),
//! and its `Result` is [`Outcome`]. Keys, modifiers and styles are tcell's, from the
//! tcell-types crate; widths and breaks come from the uniseg crate.

mod atoms;
mod commands;
mod draw;
mod keys;
mod layout;
mod message;
mod select;

pub use commands::{COMMANDS, Command, NEW_LINE, NEXT_PARAGRAPH, PREVIOUS_PARAGRAPH, REDO, UNDO};
pub use draw::{Screen, Styles};
pub use message::{MessageBox, Outcome};

#[cfg(test)]
mod tests;
