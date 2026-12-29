/*
 * Reproduces detach(NULL) crash triggered by zoom() when sel == NULL:
 *
 *   Client *c = sel;             // NULL
 *   ...
 *   detach(c);                   // detach(NULL)
 *
 * detach() walks the list until *tc == NULL and then evaluates c->next,
 * dereferencing NULL.
 *
 * Expected on old code: process crashes with 0xC0000005.
 */
#include <stdio.h>

typedef struct Client {
    struct Client *next;
} Client;

static Client *clients = NULL;

static void
detach(Client *c) {
    Client **tc;

    for (tc = &clients; *tc && *tc != c; tc = &(*tc)->next);
    *tc = c->next;
}

int
main(void) {
    printf("calling detach(NULL) via zoom with no selection\n");
    fflush(stdout);
    detach(NULL);
    return 0;
}
