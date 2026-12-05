#!/bin/sh
# Mutation smoke test: applies ONE mutation at a time to a scratch copy of safety_core.c / safety_core.h (never the real files),
# rebuilds the tests and runs them. A mutant is KILLED if the build is clean and the tests fail (or crash / hang);
# SURVIVED if the tests still pass; INVALID if it does not compile (not counted). Operators: relational flips, && <-> ||,
# +-1 on numeric constants, true <-> false, deleting a statement, negating a condition, dropping a `!`.
# Usage: sh mutate.sh [-v]    (exit status 1 if any mutant survived)
set -u
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/src"
cp "$here/../../main/safety_core.c" "$here/../../main/safety_core.h" "$work/src/"
cp "$here/test_safety.c" "$work/"
exec python3 -I - "$work" "${1:-}" <<'PY'
import re, subprocess, sys, os, shutil
work, verbose = sys.argv[1], sys.argv[2] == '-v'
CC = os.environ.get('CC', 'gcc')
flags = ['-std=c99', '-Wall', '-Wextra', '-Werror', '-pedantic', '-O0', '-fsanitize=address,undefined',
         '-fno-sanitize-recover=all']

def mutants(text):
    """yield (lineno, description, mutated_text) for every single-site mutation"""
    lines = text.split('\n')
    for i, ln in enumerate(lines):
        code = ln.split('//')[0]
        mcode = re.sub(r'/\*.*?\*/', lambda m: ' ' * len(m.group()), code)   # block comments are not code
        st = code.strip()
        if not st or st.startswith('#include') or st.startswith('#pragma') or st.startswith('/*') or st.startswith('*'):
            continue
        def emit(desc, new):
            if new != code:
                out = lines[:]
                out[i] = new + ln[len(code):]
                yield (i + 1, desc, '\n'.join(out))
        # relational operators
        for m in re.finditer(r'>=|<=|==|!=|(?<![<>=!-])>(?![>=])|(?<![<>=!-])<(?![<=])', mcode):
            op = m.group()
            for new_op in {'>=': ['>', '<'], '<=': ['<', '>'], '==': ['!='], '!=': ['=='], '>': ['>=', '<='], '<': ['<=', '>=']}[op]:
                yield from emit('%s -> %s' % (op, new_op), code[:m.start()] + new_op + code[m.end():])
        for m in re.finditer(r'&&|\|\|', mcode):
            yield from emit('%s swapped' % m.group(), code[:m.start()] + ('||' if m.group() == '&&' else '&&') + code[m.end():])
        # numeric constants (decimal and hex), +-1
        for m in re.finditer(r'(?<![\w.])(0[xX][0-9A-Fa-f]+|\d+)(?:[uU]?[lL]*)(?![\w.])', mcode):
            v = int(m.group(1), 0)
            suffix = code[m.start(1) + len(m.group(1)):m.end()]
            for d in (1, -1):
                if v + d < 0: continue
                lit = ('0x%X' % (v + d)) if m.group(1).lower().startswith('0x') else str(v + d)
                yield from emit('const %s -> %s' % (m.group(1), lit), code[:m.start(1)] + lit + suffix + code[m.end():])
        for m in re.finditer(r'\b(true|false)\b', mcode):
            yield from emit('%s -> %s' % (m.group(1), 'false' if m.group(1) == 'true' else 'true'),
                            code[:m.start()] + ('false' if m.group(1) == 'true' else 'true') + code[m.end():])
        for m in re.finditer(r'!(?!=)', mcode):
            yield from emit('drop !', code[:m.start()] + code[m.end():])
        # negate an if / else-if condition
        m = re.search(r'\bif \(', code)
        if m:
            j, depth = m.end(), 1
            while j < len(code) and depth:
                depth += (code[j] == '(') - (code[j] == ')'); j += 1
            if depth == 0:
                yield from emit('negate if', code[:m.end()] + '!(' + code[m.end():j - 1] + '))' + code[j:])
        # negate a returned boolean expression
        m = re.match(r'(\s*return )(.*);\s*$', code)
        if m and not m.group(2).startswith('c') and '{' not in m.group(2):
            yield from emit('negate return', m.group(1) + '!(' + m.group(2) + ');')
        # delete a plain statement (assignment, ++, call)
        if st.endswith(';') and not st.startswith(('return', 'sc_', 'uint', 'bool', 'sc_tick_out_t', 'sc_crash_t', 'sc_pwr_t')) \
                and re.match(r'^[\w.>\-\[\]*+ ]+(=|\+\+)|^\w+\(', st) and ' if ' not in st and not st.startswith(('if', 'else')):
            yield from emit('delete statement', re.match(r'\s*', code).group() + ';')
        # `if (c) stmt;` / `else if (c) {` : delete the then-branch statement of a one-line if
        m = re.match(r'(\s*(?:else )?if \(.*\) )(\w[^;{}]*;)\s*$', code)
        if m:
            yield from emit('delete then-statement', m.group(1) + ';')

def run(srcdir):
    exe = os.path.join(work, 'mut_test')
    if os.path.exists(exe): os.remove(exe)
    r = subprocess.run([CC] + flags + ['-I' + srcdir, os.path.join(work, 'test_safety.c'), os.path.join(srcdir, 'safety_core.c'), '-o', exe],
                       capture_output=True, text=True)
    if r.returncode != 0: return 'invalid', r.stderr.strip().split('\n')[0]
    try:
        t = subprocess.run([exe], capture_output=True, text=True, timeout=20)
    except subprocess.TimeoutExpired:
        return 'killed', 'timeout'
    return ('survived', '') if t.returncode == 0 else ('killed', '')

base, _ = run(os.path.join(work, 'src'))
orig = {f: open(os.path.join(work, 'src', f)).read() for f in ('safety_core.c', 'safety_core.h')}
# sanity: the unmutated copy must pass, otherwise every mutant would look killed
exe = os.path.join(work, 'mut_test')
assert subprocess.run([exe], capture_output=True).returncode == 0, 'baseline tests fail'
mdir = os.path.join(work, 'mut'); os.makedirs(mdir)
killed = survived = invalid = 0
surv = []
for fname in ('safety_core.c', 'safety_core.h'):
    for lineno, desc, new in mutants(orig[fname]):
        for f in orig: open(os.path.join(mdir, f), 'w').write(orig[f])
        open(os.path.join(mdir, fname), 'w').write(new)
        res, note = run(mdir)
        if res == 'killed': killed += 1
        elif res == 'invalid': invalid += 1
        else:
            survived += 1
            surv.append('%s:%d  %s    | %s' % (fname, lineno, desc, orig[fname].split('\n')[lineno - 1].strip()))
        if verbose: print('%-8s %s:%d %s' % (res, fname, lineno, desc))
print('mutants: %d valid (%d invalid/uncompilable excluded)' % (killed + survived, invalid))
print('killed: %d  survived: %d  score: %.1f%%' % (killed, survived, 100.0 * killed / max(1, killed + survived)))
for s in surv: print('SURVIVED', s)
sys.exit(1 if survived else 0)
PY
