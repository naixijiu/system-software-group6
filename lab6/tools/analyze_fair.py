"""Analyze actual challenge2_fair console records; does not execute the kernel."""
import argparse
import re
from pathlib import Path

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--priority', action='store_true', help='read original priority.c parent wait records in weight order')
    args = parser.parse_args()
    text = args.log.read_text(encoding='utf-8', errors='replace')
    if args.priority:
        rows = re.findall(r'main: pid (\d+), acc (\d+), time (\d+)', text)
        if len(rows) != 5 or 'main: wait pids over' not in text:
            parser.error('expected one complete priority.c run with five parent wait records')
        if len({pid for pid,_,_ in rows}) != 5:
            parser.error('duplicate child PID')
        data = [(i + 1, int(count), 0, 0) for i,(_,count,_) in enumerate(rows)]
        if any(c <= 0 for _,c,_,_ in data):
            parser.error('counts must be positive')
    else:
        rows = re.findall(r'\[C FAIR\] weight=(\d+) count=(\d+) start=(\d+) end=(\d+)', text)
        if len(rows) != 5 or '[C FAIR] complete' not in text:
            parser.error('expected one complete run with five child records')
        data = [(int(w), int(c), int(s), int(e)) for w,c,s,e in rows]
    if sorted(w for w,_,_,_ in data) != [1,2,3,4,5] or any(c <= 0 for _,c,_,_ in data):
        parser.error('weights must be unique 1..5 with positive counts')
    if len({(s,e) for _,_,s,e in data}) != 1:
        parser.error('children did not use a common interval')
    total = sum(c for _,c,_,_ in data)
    base = next(c for w,c,_,_ in data if w == 1)
    print('| weight | count | count/base | measured share | theoretical share | relative error |')
    print('|---:|---:|---:|---:|---:|---:|')
    for w,c,_,_ in sorted(data):
        measured, theoretical = c / total, w / 15
        print(f'| {w} | {c} | {c/base:.4f} | {measured:.4%} | {theoretical:.4%} | {(measured/theoretical-1):+.2%} |')
    print('\nCounts are throughput proxies, not measured kernel CPU ticks. Repeat runs to assess noise.')

if __name__ == '__main__':
    main()
