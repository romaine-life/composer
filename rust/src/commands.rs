//! The box's commands, by the name an app's command palette lists them under (Go:
//! commands.go).

use crate::message::{MessageBox, Outcome};

pub const NEW_LINE: &str = "new-line";
pub const NEXT_PARAGRAPH: &str = "next-paragraph";
pub const PREVIOUS_PARAGRAPH: &str = "previous-paragraph";
pub const UNDO: &str = "undo";
pub const REDO: &str = "redo";

/// One of the box's commands as an app's palette lists it.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Command {
    pub name: &'static str,
    pub description: &'static str,
    /// The keys that run it, as the palette names them.
    pub keys: &'static str,
}

/// Every command the box has, for an app's palette to list as they are and run with
/// `do_command`, so both apps name the same keys for the same thing.
pub static COMMANDS: &[Command] = &[
    Command {
        name: NEW_LINE,
        description: "Start a new line in your message",
        keys: "Shift+Enter, Alt+Enter, Ctrl+J",
    },
    Command {
        name: NEXT_PARAGRAPH,
        description: "Move to the start of your message's next line",
        keys: "Ctrl+Down",
    },
    Command {
        name: PREVIOUS_PARAGRAPH,
        description: "Move to the start of this line of your message, or the one before",
        keys: "Ctrl+Up",
    },
    Command {
        name: UNDO,
        description: "Undo your last change to your message",
        keys: "Ctrl+Z",
    },
    Command {
        name: REDO,
        description: "Redo what you undid",
        keys: "Ctrl+Y",
    },
];

impl MessageBox {
    /// Runs one of the box's commands by name. It says whether the name is one (Go:
    /// Do).
    pub fn do_command(&mut self, name: &str) -> bool {
        self.run(name) == Outcome::Handled
    }

    pub(crate) fn run(&mut self, name: &str) -> Outcome {
        match name {
            NEW_LINE => {
                if !self.replace_selection() {
                    self.save(false, '\0');
                }
                self.insert_clean("\n");
            }
            NEXT_PARAGRAPH => {
                self.selecting = false;
                self.next_paragraph();
            }
            PREVIOUS_PARAGRAPH => {
                self.selecting = false;
                self.previous_paragraph();
            }
            UNDO => {
                self.undo();
            }
            REDO => {
                self.redo();
            }
            _ => return Outcome::Unhandled,
        }
        Outcome::Handled
    }
}
