// Multi-window MW-2 (docs/049 §6.1), self-check of the masked slide's core (mwmaskcore.h) against the whole-world slide's
// own functions: on the whole grid the core must give what the slide gives today, and on a slot's rectangle what the
// slide gives on that rectangle taken out as a world of its own. Included by rebase.cpp after rebase-gaps-check.inl.
static void SelfCheckMask() {
  unsigned seed = 4242; auto rnd = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return (int)((seed >> 8) % (unsigned)n); };
  // ---- blocker 3: the sub-grid rotation against Rotate (pass Rt: chunk table, colour index) and TtRot (R-8 tables, G) ----
  { bool full = true, tt = true, sub = true, wr = true;
    static DWORD a[576], b[576], c[576], tmp[576], s[576];
    static BYTE d1[64 * 0x70], d2[64 * 0x70], d3[64 * 0x70];
    for (int run = 0; run < 200; run++) {
      const int w = 4 + rnd(21), h = 4 + rnd(21), sx = rnd(19) - 9, sz = rnd(19) - 9;
      for (int i = 0; i < w * h; i++) a[i] = (DWORD)rnd(1 << 30);
      memcpy(b, a, sizeof a); memcpy(c, a, sizeof a);
      Rotate(b, tmp, w, h, sx, sz); mwm::RotSub(c, tmp, 4, w, mwm::Full(w, h), sx, sz);
      full &= !memcmp(b, c, (size_t)w * h * 4);
      for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) wr &= Wrapped(x, z, w, h, sx, sz) == mwm::Wrapped(mwm::Full(w, h), x, z, sx, sz);
      mwm::Rect e; e.i0 = rnd(w - 1); e.i1 = e.i0 + 1 + rnd(w - e.i0); e.j0 = rnd(h - 1); e.j1 = e.j0 + 1 + rnd(h - e.j0);
      const int W = e.i1 - e.i0, H = e.j1 - e.j0;
      for (int z = 0; z < H; z++) memcpy(s + z * W, a + (e.j0 + z) * w + e.i0, (size_t)W * 4);
      Rotate(s, tmp, W, H, sx, sz);
      memcpy(c, a, sizeof a); mwm::RotSub(c, tmp, 4, w, e, sx, sz);
      for (int z = 0; z < h; z++) for (int x = 0; x < w; x++) sub &= c[z * w + x] == (mwm::Has(e, x, z) ? s[(z - e.j0) * W + x - e.i0] : a[z * w + x]);
      const int tw = 2 + rnd(7), th = 2 + rnd(7); const size_t tn = (size_t)tw * th * 0x70;
      for (size_t i = 0; i < tn; i++) d1[i] = (BYTE)rnd(256);
      memcpy(d2, d1, tn); memcpy(d3, d1, tn);
      tt &= TtRot((DWORD)(DWORD_PTR)d2, 0x70, tw, th, sx, sz) == 1;
      mwm::RotSub(d3, TtBuf(tn), 0x70, tw, mwm::Full(tw, th), sx, sz);
      tt &= !memcmp(d2, d3, tn);
    }
    Chk(full, "mask: the sub-grid rotation on the whole table = Rotate (pass Rt)");
    Chk(tt, "mask: the sub-grid rotation on the whole table = TtRot (R-8 tables, descriptor size)");
    Chk(sub, "mask: a slot's rectangle rotates as Rotate does on that rectangle alone; nothing outside it changes");
    Chk(wr, "mask: wrapped on the whole table = Wrapped (the column clear of a one-way slide)"); }
}
