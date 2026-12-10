"""The C++ GPU solver (fft_gpu_solver.h) against the stored answers of dataset v1.

Exports the chosen cells of the dataset (voxels in the program's layout, the law of the row), runs the stand-alone
tools/neural/gpu_solver_check (build command in its header) on them with the dataset's rule - void 1e-4, again with
1e-6 when the solid holds less than 98.5 % of the strain energy (97 % on 128^3) - and compares Young's and shear moduli
with what the dataset's CPU solver stored.

    /opt/anaconda3/bin/python3 tools/neural/check_gpu_solver.py --bin <gpu_solver_check> --ids 081738 139726 ...
    /opt/anaconda3/bin/python3 tools/neural/check_gpu_solver.py --bin <gpu_solver_check> --log <cellgen fft_gpu.py log>
        the cells of an earlier check of the PyTorch solver, its numbers in two more columns
"""
import argparse, json, pathlib, re, subprocess, sys, tempfile

import h5py
import numpy as np
import pandas as pd

V1 = pathlib.Path.home() / 'Documents/Dissertation/Dataset/v1'


def moduli(C):
    """E x, E y, E z, G xy, G yz, G xz of a stiffness in the order xx, yy, zz, xy, yz, xz (engineering shear)"""
    return 1.0 / np.diag(np.linalg.inv(C))


def stored(path):
    """voxels [x][y][z] and C in Pa, engineering shear (v1 files hold the tensor basis unless tagged)"""
    with h5py.File(path, 'r') as f:
        v = f['1/voxels'][...] > 0
        Cf = f['1/C_matrix'][...].astype(np.float64)
        engineering = f['1'].attrs.get('shear_basis', b'') in (b'engineering', 'engineering')
    C = np.zeros((6, 6))
    for i in range(6):
        for j in range(i, 6):
            C[i, j] = C[j, i] = Cf[i, j] * (1.0 if engineering or j < 3 else 0.5)
    return v, C


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bin', required=True)
    ap.add_argument('--ids', nargs='*', default=[])
    ap.add_argument('--log', help='a log of cellgen fft_gpu.py: its cells, and its numbers next to these')
    ap.add_argument('--tol', type=float, default=1e-5)
    ap.add_argument('--out', help='csv of the results')
    a = ap.parse_args()

    torch_rows = {}
    ids = list(a.ids)
    if a.log:
        for line in open(a.log):
            m = re.match(r'(\d{6}) .*\| E differs ([\d.]+) %, G ([\d.]+) %.*\| ([\d.]+) s here, (\d+) s in the dataset', line)
            if m:
                torch_rows[m.group(1)] = {'torch_E_%': float(m.group(2)), 'torch_G_%': float(m.group(3)), 'torch_s': float(m.group(4))}
                ids.append(m.group(1))
    if not ids:
        sys.exit('no cells: --ids or --log')
    man = pd.read_csv(V1 / 'manifest.csv', dtype={'id': str}, low_memory=False).set_index('id')

    work = pathlib.Path(tempfile.mkdtemp(prefix='gpu_check_'))
    want = {}
    with open(work / 'list.txt', 'w') as lst:
        for i in ids:
            row = man.loc[i]
            v, C = stored(V1 / 'cells' / f'{i}.hdf5')
            n = v.shape[0]
            np.ascontiguousarray(v.transpose(2, 1, 0)).astype(np.uint8).tofile(work / f'{i}.u8')   # index (iz * n + iy) * n + ix
            lst.write(f'{i} {n} {row.law_E_GPa!r} {row.law_nu!r} {row.law_aniso!r} {0.97 if n == 128 else 0.985} {work / (i + ".u8")}\n')
            want[i] = (C, row, float(v.mean()))
    print(f'{len(ids)} cells -> {work}', flush=True)

    rows = []
    proc = subprocess.Popen([a.bin, str(work / 'list.txt'), str(a.tol)], stdout=subprocess.PIPE, text=True)
    for line in proc.stdout:
        r = json.loads(line)
        C, row, density = want[r['id']]
        if 'error' in r:
            print(r['id'], 'ERROR', r['error'], flush=True)
            continue
        got = np.array(r['C']).reshape(6, 6)
        d = moduli(got) / moduli(C) - 1.0
        x = {'id': r['id'], 'group': row.group, 'grid': r['n'], 'density': density, 'eta_file': float(row.void_eta), 'eta': r['eta'],
             'E_%': float(np.abs(d[:3]).max() * 100), 'G_%': float(np.abs(d[3:]).max() * 100),
             'C_%': float(np.linalg.norm(got - C) / np.linalg.norm(C) * 100), 'iterations': r['iterations'], 'refinements': r['refinements'],
             'residual': r['residual'], 'converged': r['converged'], 'share': r['share'], 'seconds': r['seconds'], 'seconds_file': float(row.seconds)}
        x.update(torch_rows.get(r['id'], {}))
        rows.append(x)
        extra = f" | PyTorch: E {x['torch_E_%']:.3f} %, {x['torch_s']:.1f} s" if 'torch_E_%' in x else ''
        print(f"{x['id']} {str(x['group'])[:22]:22s} {x['grid']:3d}^3 density {density:.2f} void {x['eta']:.0e} (file {x['eta_file']:.0e}) | "
              f"E differs {x['E_%']:.4f} %, G {x['G_%']:.4f} %, matrix {x['C_%']:.4f} % | {x['iterations']} iterations, "
              f"residual {x['residual']:.1e}{'' if x['converged'] else ' NOT CONVERGED'}, share {x['share']:.3f} | {x['seconds']:.1f} s, "
              f"{x['seconds_file']:.0f} s in the dataset{extra}", flush=True)
    proc.wait()
    t = pd.DataFrame(rows)
    if a.out:
        t.to_csv(a.out, index=False)
    for (g, eta), q in t.groupby(['grid', 'eta']):
        line = (f"{g}^3, void {eta:.0e}, {len(q)} cells: E differs {q['E_%'].median():.4f} % median, {q['E_%'].max():.4f} % worst; "
                f"G {q['G_%'].median():.4f} % median, {q['G_%'].max():.4f} % worst; time {q.seconds.median():.1f} s median "
                f"(dataset {q.seconds_file.median():.0f} s)")
        if 'torch_E_%' in q:
            line += f"; PyTorch E {q['torch_E_%'].median():.4f} % median, {q['torch_E_%'].max():.4f} % worst, {q.torch_s.median():.1f} s median"
        print(line)


if __name__ == '__main__':
    main()
