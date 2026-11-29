# Symbolizes prof_stacks.txt (SH_PROFILE_STACKS=1) with llvm-symbolizer:
#   python tools/prof_stacks.py <prof_stacks.txt> [exe] [--top N]
# Each line: samples, then the call chain leaf first (exe frames as function names, other modules as is).
import os
import subprocess
import sys

SYM = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\Llvm\bin\llvm-symbolizer.exe"


def main():
    path = sys.argv[1]
    exe = sys.argv[2] if len(sys.argv) > 2 and not sys.argv[2].startswith('--') else os.path.join(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'main', 'bin', 'SonicHeroes.exe')
    top = int(sys.argv[sys.argv.index('--top') + 1]) if '--top' in sys.argv else 30
    rows = []
    addrs = set()
    with open(path) as f:
        for line in f:
            parts = line.split()
            if not parts:
                continue
            rows.append((int(parts[0]), parts[1:]))
            for p in parts[1:]:
                if p.startswith('exe:'):
                    addrs.add(p[4:])
    addrs = sorted(addrs)
    out = subprocess.run([SYM, '--obj=' + exe, '--functions=linkage', '--no-inlines'], input='\n'.join(addrs),
                         capture_output=True, text=True).stdout.split('\n')
    names = {}
    for i, a in enumerate(addrs):
        fn = out[i * 3] if i * 3 < len(out) else '?'
        names[a] = fn.split('(')[0]
    total = sum(n for n, _ in rows)
    for n, chain in rows[:top]:
        pretty = [names.get(p[4:], p) if p.startswith('exe:') else p.split('+')[0] for p in chain]
        print(f'{n:5d} {100.0 * n / total:5.1f}%  ' + ' <- '.join(pretty))


if __name__ == '__main__':
    main()
