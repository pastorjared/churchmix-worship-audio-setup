// Prints the settings each kind of channel starts with, for template.py
#include "../../src/engine.h"
#include <cstdio>
int main() { for (int r = 1; r < R_COUNT; r++) { auto& d = ROLES[r]; auto h = shapeOf(r); auto g = gateOf(r); auto q = [](float a, float k) { return a / (1 + .3f * fabsf(k)); };
  printf("%d|%g %d|%g %g %g|%g %g %g|%g %g %g|%g %g|%g %d|%g %g %g %g|%g %g %g %g %g\n", r, d.hpf, h.lo2, d.f1, d.g1, q(d.q1, d.g1), d.f2, d.g2, q(d.q2, d.g2), d.f3, d.g3, q(d.q3, d.g3), d.shF, d.shG, h.hc, h.hc2, d.cThr, d.cRat, d.cAtt, d.cRel, g.thr, g.lo, g.hi, g.hold, g.rel); } }
