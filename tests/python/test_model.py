import ctypes
import math
from pathlib import Path
import subprocess
import unittest
from host.refmodel.bicycle import State,simulate
ROOT=Path(__file__).resolve().parents[2]
class CState(ctypes.Structure):
    _fields_=[(k,ctypes.c_float) for k in ('x','y','psi','v','delta','a')]
class Model(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        out=ROOT/'build-host/libdyn.dylib';out.parent.mkdir(exist_ok=True)
        subprocess.run(['clang','-O2','-dynamiclib','-I'+str(ROOT/'target/common'),str(ROOT/'target/common/libgdn_dyn.c'),'-o',str(out)],check=True)
        cls.lib=ctypes.CDLL(str(out));cls.lib.gdn_dyn_step.argtypes=[ctypes.POINTER(CState),ctypes.c_float,ctypes.c_float,ctypes.c_float]
    def compare(self,steer,accel,seconds,tolerance,dt=.005):
        state=CState(0,0,0,8.33,0,0)
        for _ in range(round(seconds/dt)):self.lib.gdn_dyn_step(ctypes.byref(state),steer,accel,dt)
        reference=simulate(State(v=8.33),steer,accel,seconds)
        self.assertLess(math.hypot(state.x-reference.x,state.y-reference.y),tolerance)
        return state,reference
    def test_T1_straight(self):self.compare(0,0,10,.01)
    def test_T2_steering(self):self.compare(.1,0,5,.05)
    def test_T3_braking(self):
        a,b=self.compare(0,-5,5,.1);self.assertEqual(a.v,0);self.assertEqual(b.v,0)
    def test_T4_stop_distance(self):
        a,b=self.compare(0,-5,3,.1);self.assertTrue(8.3<a.x<8.9)
if __name__=='__main__':unittest.main()
