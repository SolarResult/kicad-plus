#!/usr/bin/env python3
"""vm.py CMD...: key ctrl-c | type TEXT | click X Y [left|right|middle] [n] | move X Y | sleep S | shot NAME  | down|up BUTTON  (screen 1920x1080; runs inside the VM container)"""
import socket,json,sys,time
s=socket.socket(socket.AF_UNIX); s.connect('/storage/qmp.sock'); f=s.makefile('rw'); f.readline()
def q(e,**a):
    f.write(json.dumps({"execute":e,"arguments":a} if a else {"execute":e})+'\n'); f.flush()
    while True:
        r=json.loads(f.readline())
        if 'return' in r: return r['return']
        if 'error' in r: raise SystemExit(r)
q('qmp_capabilities')
M={' ':'spc','-':'minus','=':'equal','.':'dot',',':'comma','/':'slash','\\':'backslash',';':'semicolon',"'":'apostrophe','[':'bracket_left',']':'bracket_right','`':'grave_accent','\n':'ret'}
S={'_':'minus','+':'equal','>':'dot','<':'comma','?':'slash','|':'backslash',':':'semicolon','"':'apostrophe','{':'bracket_left','}':'bracket_right','~':'grave_accent',**dict(zip('!@#$%^&*()','1234567890'))}
def keys(l,h=40): q('send-key',keys=[{"type":"qcode","data":k} for k in l],**{"hold-time":h}); time.sleep(h/1000+.03)
def ev(l): q('input-send-event',events=l)
def move(x,y): ev([{"type":"abs","data":{"axis":"x","value":int(x*32767/1920)}},{"type":"abs","data":{"axis":"y","value":int(y*32767/1080)}}]); time.sleep(.08)
def btn(b,d): ev([{"type":"btn","data":{"down":d,"button":b}}]); time.sleep(.04)
a=sys.argv[1:]
while a:
    c=a.pop(0)
    if c=='key': keys(a.pop(0).split('+'))
    elif c=='type':
        for ch in a.pop(0):
            if ch in S: keys(['shift',S[ch]])
            elif ch.isupper(): keys(['shift',ch.lower()])
            else: keys([M.get(ch,ch)])
    elif c=='move': move(int(a.pop(0)),int(a.pop(0)))
    elif c=='click':
        move(int(a.pop(0)),int(a.pop(0))); b='left'; n=1
        if a and a[0] in('left','right','middle'): b=a.pop(0)
        if a and a[0].isdigit(): n=int(a.pop(0))
        for _ in range(n): btn(b,True); btn(b,False)
    elif c=='down': btn(a.pop(0),True)
    elif c=='up': btn(a.pop(0),False)
    elif c=='sleep': time.sleep(float(a.pop(0)))
    elif c=='shot': q('screendump',filename=f'/shared/out/{a.pop(0)}.png',format='png')
