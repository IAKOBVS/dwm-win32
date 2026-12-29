void
bstack(void) {
    int x, y, h, w, mh;
    unsigned int i, n;
    Client *c;

    for (n = 0, c = nexttiled(clients); c; c = nexttiled(c->next), n++);
    if (n == 0)
        return;

    c = nexttiled(clients);
    mh = mfact * wh;
    resizeg(c, wx, wy, ww, n == 1 ? wh : mh);

    if (--n == 0)
        return;

    x = wx;
    y = wy + mh;
    w = ww / n;
    h = wh - mh;
    if (h < bh)
        h = wh;

    for (i = 0, c = nexttiled(c->next); c; c = nexttiled(c->next), i++) {
        int cw = (i + 1 == n) ? wx + ww - x : w;
        resizeg(c, x, y, cw, h);
        x += w;
    }
}
