import sys,subprocess,re,bisect
elf,prof,ngaps=sys.argv[1],sys.argv[2],float(sys.argv[3]) if len(sys.argv)>3 else 0
nm=subprocess.run(['avr-nm','-n',elf],capture_output=True,text=True).stdout
syms=[]
for l in nm.splitlines():
    p=l.split()
    if len(p)==3 and p[1] in 'tT' and not re.match(r'L0|L_|\.L|L0\^|\.Loc|__trampolines|__ctors|__dtors|__init|_etext|etext',p[2]):
        a=int(p[0],16)
        if a<0x800000: syms.append((a,p[2]))
syms.sort(); A=[a for a,_ in syms]
from collections import Counter
cy=Counter();ent=Counter();tot=0
for l in open(prof):
    a,c,h=l.split(); a=int(a,16);c=int(c);h=int(h)
    i=bisect.bisect_right(A,a)-1; n=syms[i][1]; cy[n]+=c; tot+=c
    if a==syms[i][0]: ent[n]+=h
print('total Mcycles %.2f'%(tot/1e6))
for n,c in cy.most_common(int(sys.argv[4]) if len(sys.argv)>4 else 28):
    print('%5.1f%% %8.0f cyc/scan  %7.1f calls/scan  %7.0f cyc/call  %s'%(100*c/tot,c/ngaps if ngaps else 0,ent[n]/ngaps if ngaps else 0,c/ent[n] if ent[n] else 0,n))
