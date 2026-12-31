"""One lifted function, out of a lift folder, as a C file of its own (for a
test that runs it beside a native version).

    python3 -I tools/extract_lifted_fn.py GEN_DIR sub_XXXXXXXX NEW_NAME OUT.c

The body is copied as lifted. A call that tools/patch_gen_gta2.py put at its
top (`{ extern ...; if (...) return; }` on the opening line) is left out, so
the file is the lifted code alone.
"""
import glob, os, re, sys

gen, fn, name, out = sys.argv[1:5]
opening = re.compile(r'^void %s\(void\) \{(.*)$' % re.escape(fn))
for p in sorted(glob.glob(os.path.join(gen, 'recomp_0*.c'))):
    lines = open(p, encoding='utf-8', newline='').read().split('\n')
    for i, line in enumerate(lines):
        m = opening.match(line)
        if not m:
            continue
        rest = m.group(1).strip()
        if rest and not (rest.startswith('{ extern') and rest.endswith('}')):
            sys.exit('%s: unexpected text on the opening line of %s: %s' % (p, fn, rest))
        try:
            j = lines.index('}', i + 1)
        except ValueError:
            sys.exit('%s: no end of %s' % (p, fn))
        body = ['void %s(void) {' % name] + lines[i + 1:j + 1]
        src = ('/* %s from %s (tools/extract_lifted_fn.py): generated, do not edit */\n'
               '#define RECOMP_GENERATED_CODE\n#include "recomp_types.h"\n#include <math.h>\n#include <string.h>\n\n'
               % (fn, os.path.basename(p))) + '\n'.join(body) + '\n'
        os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
        if not os.path.exists(out) or open(out, encoding='utf-8').read() != src:
            open(out, 'w', encoding='utf-8').write(src)
        sys.exit(0)
sys.exit('%s: no %s in %s' % (sys.argv[0], fn, gen))
