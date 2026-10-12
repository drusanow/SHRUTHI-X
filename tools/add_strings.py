"""Insert new strings into the generated shruthi resources.cc/.h string table,
renumbering every STR_RES_* id after each insertion point."""
import re, sys
src = sys.argv[1]
cc_p, h_p = src + '/shruthi/resources.cc', src + '/shruthi/resources.h'
cc, h = open(cc_p).read(), open(h_p).read()

def ident(text):
    return re.sub(r'[^a-z0-9]', '_', text.lower())

# (anchor STR_RES define name, [new strings]) -- inserted right after anchor.
inserts = [
    ('STR_RES__LF2', ['drv', 'fld']),
    ('STR_RES__LFO_2', ['drive', 'fold']),
    ('STR_RES_TRIANG', ['morph', 'synsaw', 'synsqr', 'sinfld', '3saw', '3sqr', 'vosim']),
]

defs = {m.group(1): int(m.group(2)) for m in re.finditer(r'#define (STR_RES_\w+) (\d+)', h)}
tbl_start = cc.index('string_table[] = {')
tbl_end = cc.index('};', tbl_start)
entries = re.findall(r'(str_res_\w*),', cc[tbl_start:tbl_end])

# Process inserts from highest index to lowest so indices stay valid.
plan = sorted(((defs[a], a, new) for a, new in inserts), reverse=True)
new_decls, new_defines = [], []
for idx, anchor, new in plan:
    pos = idx + 1
    names = []
    for text in new:
        name = 'str_res_' + ident(text)
        if ('static const prog_char %s[]' % name) not in cc and name not in [d[0] for d in new_decls]:
            new_decls.append((name, text))
        names.append(name)
    entries[pos:pos] = names
    # Renumber existing defines >= pos.
    k = len(new)
    for d, v in list(defs.items()):
        if v >= pos:
            defs[d] = v + k
    for d, (n, text) in list(new_defines):
        pass
    # Shift previously planned (higher) new defines too.
    new_defines = [(d, (v + k if v >= pos else v, t)) for d, (v, t) in new_defines]
    for j, text in enumerate(new):
        dname = 'STR_RES_' + ident(text).upper()
        if dname not in defs:
            new_defines.append((dname, (pos + j, text)))

# Rewrite table.
table = 'string_table[] = {\n' + ''.join('  %s,\n' % e for e in entries)
cc = cc[:tbl_start] + table + cc[tbl_end:]
# Add declarations before the table.
decl_anchor = cc.index('\n\nPROGMEM const prog_char* const string_table')
cc = cc[:decl_anchor] + ''.join(
    '\nstatic const prog_char %s[] PROGMEM = "%s";' % (n, t) for n, t in new_decls) + cc[decl_anchor:]
# Rewrite defines.
def repl(m):
    return '#define %s %d' % (m.group(1), defs[m.group(1)])
h = re.sub(r'#define (STR_RES_\w+) (\d+)', repl, h)
last = list(re.finditer(r'#define STR_RES_\w+ \d+.*\n', h))[-1]
h = h[:last.end()] + ''.join('#define %s %d  // %s\n' % (d, v, t) for d, (v, t) in sorted(new_defines, key=lambda x: x[1][0])) + h[last.end():]
open(cc_p, 'w').write(cc); open(h_p, 'w').write(h)
print('table size', len(entries), 'new decls', new_decls)
for d, (v, t) in new_defines: print(d, v, t)
