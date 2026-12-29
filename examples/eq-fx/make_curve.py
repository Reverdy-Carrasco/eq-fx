# Writes curve.h: the cubic (0, 0) (120, 0) (120, 1) (180, 1) at the middle of each of 180 columns.
P=lambda t:360*t*(1-t)**2+360*t*t*(1-t)+180*t**3
S=lambda t:3*t*t-2*t**3
a=[];b=[]
def inv(x):
    lo,hi=0.,1.
    for _ in range(60):
        m=(lo+hi)/2
        if P(m)<x: lo=m
        else: hi=m
    return lo
for c in range(180):
    a.append(round(4096*S(inv(c+.5))))
    b.append(round(65536*(S(inv(min(c+.55,180)))-S(inv(c+.45)))/.1))
f=lambda v:",\n".join("    "+", ".join(map(str,v[i:i+15])) for i in range(0,180,15))
open('curve.h','w').write("""// Written by a small script. The curve of the unit's EQ page between two bands: the cubic from (0, 0) to (180, 1) whose
// two middle points lie at x 120, at the middle of each of the 180 columns. RISE: how far it has come, in 4096ths.
// STEEP: how fast it goes there, in 65536ths a column. The second half is the first one turned round.
static const unsigned short RISE[180] = {
%s
};
static const unsigned short STEEP[180] = {
%s
};
"""%(f(a),f(b)))
