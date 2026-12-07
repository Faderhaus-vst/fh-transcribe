"""Reference output of the original Basic Pitch model (onnxruntime) for one deterministic window.
Tests/TranscribeTest.cpp compares our C++ implementation against it.
Usage: python make_reference.py nmp.onnx Tests/data/reference-window.bin"""
import sys, struct, numpy as np, onnxruntime as ort
n = 43844
t = np.arange(n, dtype=np.float64) / 22050.0
# C4 + E4 (from 0.5 s) + G4 (until 1.2 s) + a little A2 with harmonics
x = (0.3*np.sin(2*np.pi*261.63*t) + 0.2*np.sin(2*np.pi*329.63*t)*(t > 0.5) + 0.2*np.sin(2*np.pi*392.0*t)*(t < 1.2)
     + 0.15*np.sin(2*np.pi*110.0*t) + 0.07*np.sin(2*np.pi*220.0*t)).astype(np.float32)
sess = ort.InferenceSession(sys.argv[1])
out = dict(zip([o.name for o in sess.get_outputs()], sess.run(None, {sess.get_inputs()[0].name: x[None, :, None]})))
note, onset = out['StatefulPartitionedCall:1'][0], out['StatefulPartitionedCall:2'][0]
with open(sys.argv[2], 'wb') as f:
    f.write(b'PBRF'); f.write(struct.pack('<II', 172, 88))
    f.write(note.astype('<f4').tobytes()); f.write(onset.astype('<f4').tobytes())
print('max note', note.max(), 'max onset', onset.max())
