"""根据本轮原始日志产生独立验收包和报告副本，不覆盖原报告。"""
import re,sys,zipfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
logs=Path(sys.argv[1]).resolve()
def read(name):
 p=logs/name
 return p.read_text(errors='replace') if p.exists() else ''
results=[]
passed=True
for s in ('rr','stride','fifo','sjf','prr','cfs'):
 cls=('RR' if s=='rr' else s)+'_scheduler'
 grade=read(s+'-grade.log')
 g=read(s+'-injected.log')
 q=read(s+'-qemu.log')
 score=re.findall(r'Total Score:\s*(\d+/\d+)',grade)
 def done(x):
  return all(m in x for m in ('sched class: '+cls,'name = "priority"','sched result:', 'all user-mode processes have quit.', 'init check memory pass.')) and 'panic' not in x.lower()
 normal=done(q) and read(s+'-qemu.status').strip()=='0'
 checked=done(g) and all('[Test '+k+' Scheduler] PASS' in g for k in ('RR','Stride'))
 ok=checked and read(s+'-grade.status').strip()=='0' and score==['60/60']
 passed &= ok and normal
 results.append('| '+' | '.join([s,'通过' if normal else '待查',score[-1] if score else '无分数','通过' if ok else '待查'])+' |')
status='六种配置均完成 QEMU 和 make grade 验收。' if passed else '本轮验收有未通过项，见下表和原始日志。'
table='\n'.join(['| 配置 | 普通 QEMU | make grade 原始分数 | 注入运行及评分核对 |','|---|---|---|---|']+results)
summary=status+'\n\n'+table+'\n'
print(summary)
(logs/'summary.md').write_text(summary)
report=(root/'report/report.md').read_text()
report=report.replace('本版等待六配置 WSL 重跑。',status).replace('<!-- ACCEPTANCE -->',summary)
for s in ('rr','stride','fifo','sjf','prr','cfs'):
 report+='\n#### '+s+' 本轮 make grade 输出\n\n```text\n'+read(s+'-grade.log').rstrip()+'\n```\n'
archive=root/('Lab6_'+logs.name+'.zip')
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED) as z:
 for sub in ('code','report','tools','logs','patches'):
  for f in (root/sub).rglob('*'):
   rel=f.relative_to(root)
   if not f.is_file() or {'obj','bin','.git','__pycache__'} & set(rel.parts):continue
   if rel.parts[0]=='logs' and rel.parts[1].startswith('accept-') and logs not in f.parents:continue
   if str(rel) in ['report/report.md','code/.qemu.out','code/debug.log']:continue
   z.write(f,'lab6/'+str(rel))
 z.writestr('lab6/report/report.md',report)
 z.write(root/'README.md','lab6/README.md')
print('结果包:',archive.name)
sys.exit(0 if passed else 1)
