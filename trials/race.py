"""Runs one live test many times and prints what WebKit said when it failed: race.py <times> <function>"""
import collections, re, subprocess, sys

orders = collections.Counter()
shown = 0
for _ in range(int(sys.argv[1])):
    out = subprocess.run(['build/tests/tst_mobilewebview_e2e', sys.argv[2]],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace').stdout
    said = [line[line.index('SAYS'):] for line in out.splitlines() if 'SAYS' in line]
    failed = 'FAIL!' in out
    ports = []
    for port in re.findall(r'127.0.0.1:(\d+)', '\n'.join(said)):
        if port not in ports:
            ports.append(port)
    plain = '\n'.join(said)
    for number, port in enumerate(ports):
        plain = plain.replace(port, 'site%d' % (number + 1))
    addresses = []
    for address in re.findall(r'0x[0-9a-f]+', plain):
        if address not in addresses:
            addresses.append(address)
    for number, address in enumerate(addresses):
        plain = plain.replace(address, 'load%d' % (number + 1))
    orders[('RED  ' if failed else 'green') + '\n' + plain] += 1
    if failed and shown < 2:
        shown += 1
        print('\n'.join(line for line in out.splitlines() if re.match(r'FAIL!|   (Actual|Expected)', line)))
for order, count in orders.most_common():
    print('--- %d times %s' % (count, order))
