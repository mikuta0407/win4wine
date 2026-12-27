/* Whether a prefix is up to date with a Wine (session/prefix-update.c). */
#ifndef WIN4WINE_PREFIX_UPDATE_H
#define WIN4WINE_PREFIX_UPDATE_H

typedef enum {
    PREFIX_CURRENT,  /* updated from this Wine, or the user disabled its updates */
    PREFIX_OUTDATED, /* Wine's next program in it updates it by itself */
    PREFIX_UPDATING, /* an update by w4w did not get to its end; Wine leaves it alone */
} PrefixUpdate;

/* WINE is the program (resolved); PREFIX the prefix's folder. */
PrefixUpdate prefix_update(const char *wine, const char *prefix);

#endif
