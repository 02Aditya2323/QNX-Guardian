"""Independent Python bicycle reference. No shared C code or imports."""
from dataclasses import dataclass
from math import sin,cos,tan
@dataclass
class State:
    x:float=0
    y:float=0
    psi:float=0
    v:float=0
    delta:float=0
    a:float=0

def clamp(x,lo,hi):return min(hi,max(lo,x))
def step(s,steer,accel,dt):
    s.delta=clamp(s.delta+clamp((steer-s.delta)/.1,-.6,.6)*dt,-.5,.5)
    s.a+=(clamp(accel,-6,2.5)-s.a)*dt/.2
    s.v=max(0,s.v+s.a*dt)
    s.psi+=s.v/2.7*tan(s.delta)*dt
    s.x+=s.v*cos(s.psi)*dt;s.y+=s.v*sin(s.psi)*dt
    return s

def simulate(initial,steer,accel,seconds,dt=.0002):
    s=State(**vars(initial))
    for _ in range(round(seconds/dt)):step(s,steer,accel,dt)
    return s
