# Leaf samples of the last SH_PROFILE run attributed to the innermost (inlined) function and line:
#   python tools/prof_inline.py <prof_samples.txt> <exe> [--top N] [--filter substr]
# Shows where time goes inside big functions whose callees were inlined (prof_top.sh only names the caller).
import collections
import os
import subprocess
import sys

SYM = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\bin\llvm-symbolizer.exe"


def main():
    samples, exe = sys.argv[1], sys.argv[2]
    top = int(sys.argv[sys.argv.index('--top') + 1]) if '--top' in sys.argv else 40
    filt = sys.argv[sys.argv.index('--filter') + 1] if '--filter' in sys.argv else None
    rows = [l.split() for l in open(samples) if l.strip()]
    addrs = '\n'.join(r[0] for r in rows) + '\n'
    out = subprocess.run([SYM, '--obj=' + exe, '--functions=short'], input=addrs, capture_output=True, text=True).stdout
    blocks = out.split('\n\n')
    by_line = collections.Counter()
    by_func = collections.Counter()
    total = 0
    for r, b in zip(rows, blocks):
        lines = [l for l in b.strip().split('\n') if l]
        n = int(r[1])
        total += n
        if len(lines) < 2:
            continue
        outer = lines[-2]
        if filt and filt not in outer:
            continue
        func, loc = lines[0], os.path.basename(lines[1])
        by_func[func] += n
        by_line[func + ' @ ' + loc] += n
    print('total', total)
    print('-- innermost functions')
    for k, v in by_func.most_common(top):
        print(v, k[:150])
    print('-- innermost lines')
    for k, v in by_line.most_common(top):
        print(v, k[:170])


main()
