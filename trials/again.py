"""Runs tests of the live file again and again: again.py <times> <function>..."""
import collections, re, subprocess, sys

times, functions = int(sys.argv[1]), sys.argv[2:]
verdicts = collections.Counter()
for _ in range(times):
    out = subprocess.run(['build/tests/tst_mobilewebview_e2e', *functions],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace').stdout
    for word, name in re.findall(r'^(PASS|FAIL!)\s+: \w+::(\w+\([^)]*\))', out, re.M):
        verdicts[word, name] += 1
    if 'FAIL!' in out or 'Totals:' not in out:
        print('\n'.join(line for line in out.splitlines()
                        if re.match(r'FAIL!|   (Actual|Expected|Loc)|Totals', line)) or out[-3000:], flush=True)
for (word, name), count in sorted(verdicts.items()):
    print('%-5s %3d  %s' % (word, count, name))
sys.exit(any(word == 'FAIL!' for word, _ in verdicts))
