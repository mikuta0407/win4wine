/* The names that the root helpers take for a user. The distributions differ in
 * what they allow (Fedora: capitals and dots too), and the account's existence is
 * checked apart: this keeps out what would need quoting in a polkit rule. */
#pragma once
#include <glib.h>
#include <stdbool.h>
#include <string.h>

static inline bool user_name_ok(const char *name)
{
    if (!*name || *name == '-' || !strcmp(name, ".") || !strcmp(name, ".."))
        return false;
    for (const char *c = name; *c; c++)
        if (!g_ascii_isalnum(*c) && !strchr("_.-", *c))
            return false;
    return true;
}
