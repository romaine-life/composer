// The box's commands, by the name an app's command palette lists them under (Go: commands.go).
#include "internal.h"

const struct composer_command composer_commands[] = {
    {COMPOSER_NEW_LINE, STR("Start a new line in your message"), STR("Shift+Enter, Alt+Enter, Ctrl+J")},
    {COMPOSER_NEXT_PARAGRAPH, STR("Move to the start of your message's next line"), STR("Ctrl+Down")},
    {COMPOSER_PREVIOUS_PARAGRAPH, STR("Move to the start of this line of your message, or the one before"),
     STR("Ctrl+Up")},
    {COMPOSER_UNDO, STR("Undo your last change to your message"), STR("Ctrl+Z")},
    {COMPOSER_REDO, STR("Redo what you undid"), STR("Ctrl+Y")},
};
const size_t composer_commands_count = sizeof composer_commands / sizeof composer_commands[0];

bool composer_do(struct composer_box *b, str name) {
    return composer_run(b, name) == COMPOSER_HANDLED;
}

enum composer_outcome composer_run(struct composer_box *b, str name) {
    if (str_eq(name, COMPOSER_NEW_LINE)) {
        if (!composer_replace_selection(b)) {
            composer_save(b, false, 0);
        }
        composer_insert_clean(b, STR("\n"));
    } else if (str_eq(name, COMPOSER_NEXT_PARAGRAPH)) {
        b->selecting = false;
        composer_next_paragraph(b);
    } else if (str_eq(name, COMPOSER_PREVIOUS_PARAGRAPH)) {
        b->selecting = false;
        composer_previous_paragraph(b);
    } else if (str_eq(name, COMPOSER_UNDO)) {
        (void)composer_undo(b);
    } else if (str_eq(name, COMPOSER_REDO)) {
        (void)composer_redo(b);
    } else {
        return COMPOSER_UNHANDLED;
    }
    return COMPOSER_HANDLED;
}
