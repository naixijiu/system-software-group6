import ctypes as c,glob
l=c.CDLL('libclang-19.so.19')
p=c.c_void_p
def fn(n,r,*a):
 f=getattr(l,'clang_'+n);f.argtypes=a;f.restype=r;return f
class S(c.Structure):_fields_=[('data',p),('f',c.c_uint)]
idx=fn('createIndex',p,c.c_int,c.c_int)(0,0)
files=glob.glob('kern/*/*.c')+glob.glob('libs/*.c')+glob.glob('user/**/*.c',recursive=True)
err=0
for f in files:
 a=['-target','riscv64-unknown-elf','-march=rv64gc','-nostdinc','-ffreestanding','-std=gnu99','-Ilibs','-DLAB6_CLASS=stride_sched_class']+(['-Iuser/libs'] if f.startswith('user/') else ['-I'+d for d in glob.glob('kern/*/')])
 t=fn('parseTranslationUnit',p,p,c.c_char_p,p,c.c_int,p,c.c_int,c.c_int)(idx,f.encode(),(c.c_char_p*len(a))(*(i.encode() for i in a)),len(a),None,0,0)
 assert t
 for i in range(fn('getNumDiagnostics',c.c_int,p)(t)):
  d=fn('getDiagnostic',p,p,c.c_int)(t,i)
  if fn('getDiagnosticSeverity',c.c_int,p)(d)>=3:
   err+=1;print(fn('getCString',c.c_char_p,S)(fn('formatDiagnostic',S,p,c.c_int)(d,3)).decode())
 fn('disposeTranslationUnit',None,p)(t)
print('RV64 libclang syntax check:',len(files),'files,',err,'errors')
raise SystemExit(bool(err))
