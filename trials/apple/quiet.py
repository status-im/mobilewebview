"""Shows what the log of WebKit says around the longest silences of the pages that leave: quiet.py <file>"""
import re, sys

lines = [line.rstrip() for line in open(sys.argv[1], errors='replace') if re.match(r'\d{4}-', line)]
seconds = lambda line: sum(float(part) * unit for part, unit in zip(line.split()[1].split(':'), (3600, 60, 1)))
# What moves a navigation on, not the messages of the page.
step = re.compile(r'decidePolicy|PolicyDecision|didStartProvisional|didCommit|didFinishLoad|launch|Launch|ProvisionalPage|'
                  r'NetworkResourceLoader|swap|Swap|WebProcessCache|SuspendedPage|SafeBrowsing|didReceiveResponse|start_connect|connected|failed|wait')
steps = [line for line in lines if step.search(line)]
gaps = sorted(range(1, len(steps)), key=lambda i: seconds(steps[i]) - seconds(steps[i - 1]), reverse=True)[:2]
for i in gaps:
    print('== silent for %.2f s' % (seconds(steps[i]) - seconds(steps[i - 1])))
    for line in steps[max(0, i - 45):i] + ['-' * 40] + steps[i:i + 25]:
        print('KIT ' + line[11:300])
