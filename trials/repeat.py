"""Runs the live tests again and again and shows how close each one comes to its timeouts."""
import collections, subprocess, sys
import xml.etree.ElementTree as ET

times, failed = collections.defaultdict(list), []
for run in range(int(sys.argv[1])):
    for test in ('tst_mobilewebview_e2e', 'tst_userscripts_manager'):
        out = subprocess.run(['build/tests/' + test, '-o', 'report.xml,junitxml', '-o', '-,txt'],
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
        for case in ET.parse('report.xml').getroot().iter('testcase'):
            times[test[4:] + '.' + case.get('name')].append(float(case.get('time') or 0))
            if case.find('failure') is not None or case.find('error') is not None:
                failed.append('run %d: %s.%s' % (run, test[4:], case.get('name')))
        if out.returncode:
            failed.append('run %d: %s exits with %d' % (run, test, out.returncode))
            print(out.stdout[-3000:])
for name, spent in sorted(times.items(), key=lambda item: -max(item[1])):
    print('TIME max %6.2f s  median %6.2f s  runs %3d  %s' % (max(spent), sorted(spent)[len(spent) // 2], len(spent), name))
print('FAILED ' + '; '.join(failed) if failed else 'ALL GREEN')
sys.exit(1 if failed else 0)
