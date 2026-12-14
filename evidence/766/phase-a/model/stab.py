import sys
amp=int(sys.argv[1]); N=int(sys.argv[2]); sys.argv=['x','0']
import seqsim as s, branches as b, classify, random
hs=classify.rand_hulls(N); rng=random.Random(5)
sc=[];sa=[];ov=0
for p in hs:
    c0,_,_=s.check_polygon(p); a0,_,o=b.check_A(p); ov+=o
    mc=ma=0
    for k in range(4):
        n=s.noisy(p,rng,amp)
        c1,_,_=s.check_polygon(n); a1,_,_=b.check_A(n)
        mc=max(mc,s.hausdorff_support(c0,c1)); ma=max(ma,s.hausdorff_support(a0,a1))
    sc.append(mc/1e6); sa.append(ma/1e6)
def summ(v):
    v=sorted(v); return 'n>0.1mm %d, n>0.01mm %d, max %.3f'%(sum(x>0.1 for x in v),sum(x>0.01 for x in v),v[-1])
print('amp',amp,'current:',summ(sc)); print('amp',amp,'A      :',summ(sa),'overflow',ov)
