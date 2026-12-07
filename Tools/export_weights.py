"""Export Basic Pitch (nmp.onnx, Apache-2.0, Spotify) weights into a flat float32 file for PB Transcribe.
Usage: python export_weights.py nmp.onnx out.bin"""
import sys, struct, onnx, numpy as np
from onnx import numpy_helper
m = onnx.load(sys.argv[1]); g = m.graph
I = {t.name: numpy_helper.to_array(t) for t in g.initializer}
convs = [n for n in g.node if n.op_type == 'Conv']
def w(n): return I[n.input[1]]
def b(n): return I[n.input[2]]
k36 = [n for n in convs if w(n).shape == (36,1,1,256)]
# first two 36-bin convs act on the full-rate signal: the one followed by Neg is 'imag'
consumers = lambda out: [n for n in g.node if out in n.input]
negated = [n for n in k36[:2] if consumers(n.output[0])[0].op_type == 'Neg']
plain = [n for n in k36[:2] if consumers(n.output[0])[0].op_type != 'Neg']
kr, ki = w(plain[0]).reshape(36,256), w(negated[0]).reshape(36,256)
lp = [n for n in convs if w(n).shape == (1,1,1,256)][0]
scale = [v for v in I.values() if v.shape == (309,1,1)][0].ravel()
muls = [n for n in g.node if n.op_type in ('Mul','Add') and n.input[1] in I and I[n.input[1]].shape == (1,)]
bn_s = float(I[[n for n in muls if n.op_type=='Mul'][0].input[1]][0]); bn_b = float(I[[n for n in muls if n.op_type=='Add'][0].input[1]][0])
by = lambda shape: [n for n in convs if w(n).shape == shape][0]
c1, c2 = by((8,8,3,39)), by((1,8,5,5))
n1, n2 = by((32,1,7,7)), by((1,32,7,3))
o1, o2 = by((32,8,5,5)), by((1,33,3,3))
parts = [kr, ki, w(lp).ravel(), scale, np.array([bn_s, bn_b], np.float32),
         w(c1), b(c1), w(c2), b(c2), w(n1), b(n1), w(n2), b(n2), w(o1), b(o1), w(o2), b(o2)]
flat = np.concatenate([np.asarray(p, np.float32).ravel() for p in parts])
with open(sys.argv[2], 'wb') as f:
    f.write(b'PBTM'); f.write(struct.pack('<I', flat.size)); f.write(flat.astype('<f4').tobytes())
print('floats', flat.size, 'bn', bn_s, bn_b, 'lp bias', b(lp))
